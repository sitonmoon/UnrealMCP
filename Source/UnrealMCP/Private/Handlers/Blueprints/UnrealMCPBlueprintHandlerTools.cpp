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

FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListDispatchers(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}

	TArray<TSharedPtr<FJsonValue>> Dispatchers;
	for (const FBPVariableDescription& Variable : Blueprint->NewVariables)
	{
		if (Variable.VarType.PinCategory == UEdGraphSchema_K2::PC_MCDelegate)
		{
			Dispatchers.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeDispatcher(Blueprint, Variable))));
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("dispatchers"), Dispatchers);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("dispatchers"), Params);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddDispatcher(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!_BlueprintHandler::CanEditDispatchers(Blueprint))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidBlueprint"), TEXT("This Blueprint cannot have event dispatchers"));
	}
	if (Params->HasField(TEXT("returns")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Event dispatchers have no return value"));
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	FString Code;
	if (!_BlueprintHandler::CheckNewName(Blueprint, Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!_BlueprintHandler::PreparseSignature(Params, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	bool bHasParameters = false;
	TArray<_BlueprintHandler::SignaturePin> Parameters;
	if (!_BlueprintHandler::ParseSignaturePins(Params, TEXT("parameters"), false, Parameters, bHasParameters, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const FName DispatcherName(*Name);
	FEdGraphPinType DelegateType;
	DelegateType.PinCategory = UEdGraphSchema_K2::PC_MCDelegate;
	if (!FBlueprintEditorUtils::AddMemberVariable(Blueprint, DispatcherName, DelegateType))
	{
		return FUnrealMCPResult::Error(TEXT("AddDispatcherFailed"), TEXT("Failed to add event dispatcher"));
	}

	const UEdGraphSchema_K2* Schema = GetDefault<UEdGraphSchema_K2>();
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, DispatcherName, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	if (!Graph)
	{
		FBlueprintEditorUtils::RemoveMemberVariable(Blueprint, DispatcherName);
		return FUnrealMCPResult::Error(TEXT("AddDispatcherFailed"), TEXT("Failed to create dispatcher signature"));
	}
	Graph->bEditable = false;
	Schema->CreateDefaultNodesForGraph(*Graph);
	Schema->CreateFunctionGraphTerminators(*Graph, static_cast<UClass*>(nullptr));
	Schema->AddExtraFunctionFlags(Graph, FUNC_BlueprintCallable | FUNC_BlueprintEvent | FUNC_Public);
	Schema->MarkFunctionEntryAsEditable(Graph, true);
	Blueprint->DelegateSignatureGraphs.Add(Graph);
	if (bHasParameters && !_BlueprintHandler::ApplySignaturePins(_BlueprintHandler::FindGraphEntry(Graph), Parameters, EGPD_Output, Error))
	{
		FBlueprintEditorUtils::RemoveGraph(Blueprint, Graph);
		FBlueprintEditorUtils::RemoveMemberVariable(Blueprint, DispatcherName);
		return _BlueprintHandler::PinListError(Error);
	}

	const FBPVariableDescription* Created = _BlueprintHandler::FindDispatcher(Blueprint, DispatcherName);
	TSharedPtr<FJsonObject> Payload = Created ? _BlueprintHandler::DescribeDispatcher(Blueprint, *Created) : MakeShared<FJsonObject>();
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveDispatcher(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	const FName DispatcherName(*Name);
	UEdGraph* SignatureGraph = FBlueprintEditorUtils::GetDelegateSignatureGraphByName(Blueprint, DispatcherName);
	if (!_BlueprintHandler::FindDispatcher(Blueprint, *Name) && !SignatureGraph)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("DispatcherNotFound"),
			TEXT("event dispatcher"),
			Name,
			FString::Printf(TEXT("Event dispatcher '%s' was not found"), *Name),
			_BlueprintHandler::DispatcherNames(Blueprint));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	_BlueprintHandler::RemoveDispatcherNodes(Blueprint, DispatcherName);
	if (SignatureGraph)
	{
		FBlueprintEditorUtils::RemoveGraph(Blueprint, SignatureGraph);
	}
	FBlueprintEditorUtils::RemoveMemberVariable(Blueprint, DispatcherName);
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetBoolField(TEXT("removed"), true);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetDispatcher(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (Params->HasField(TEXT("returns")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Event dispatchers have no return value"));
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (!_BlueprintHandler::FindDispatcher(Blueprint, *Name))
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("DispatcherNotFound"),
			TEXT("event dispatcher"),
			Name,
			FString::Printf(TEXT("Event dispatcher '%s' was not found"), *Name),
			_BlueprintHandler::DispatcherNames(Blueprint));
	}

	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	FString NewName = Name;
	if (bHasNewName && !Params->TryGetStringField(TEXT("new_name"), NewName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name must be a string"));
	}
	NewName = NewName.TrimStartAndEnd();
	const bool bRename = bHasNewName && !NewName.Equals(Name);
	bool bHasParameters = false;
	TArray<_BlueprintHandler::SignaturePin> Parameters;
	if (!_BlueprintHandler::PreparseSignature(Params, Error)
		|| !_BlueprintHandler::ParseSignaturePins(Params, TEXT("parameters"), false, Parameters, bHasParameters, Error))
	{
		return _BlueprintHandler::PinListError(Error);
	}
	if (!bRename && !bHasParameters)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name or parameters is required"));
	}
	if (bRename)
	{
		FString Code;
		if (!_BlueprintHandler::CheckNewName(Blueprint, NewName, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (bRename)
	{
		FBlueprintEditorUtils::RenameMemberVariable(Blueprint, *Name, *NewName);
	}
	const FName FinalName(*NewName);
	if (bHasParameters)
	{
		UEdGraph* Graph = FBlueprintEditorUtils::GetDelegateSignatureGraphByName(Blueprint, FinalName);
		if (!Graph || !_BlueprintHandler::ApplySignaturePins(_BlueprintHandler::FindGraphEntry(Graph), Parameters, EGPD_Output, Error))
		{
			return _BlueprintHandler::PinListError(Error.IsEmpty() ? TEXT("Dispatcher signature was not found") : Error);
		}
	}

	const FBPVariableDescription* Updated = _BlueprintHandler::FindDispatcher(Blueprint, FinalName);
	TSharedPtr<FJsonObject> Payload = Updated ? _BlueprintHandler::DescribeDispatcher(Blueprint, *Updated) : MakeShared<FJsonObject>();
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListTimelines(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	TArray<TSharedPtr<FJsonValue>> Timelines;
	for (UTimelineTemplate* Timeline : Blueprint->Timelines)
	{
		if (Timeline)
		{
			Timelines.Add(MakeShareable(new FJsonValueObject(_BlueprintHandler::DescribeTimeline(Blueprint, Timeline))));
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("timelines"), Timelines);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("timelines"), Params);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddTimeline(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!FBlueprintEditorUtils::DoesSupportTimelines(Blueprint))
	{
		return FUnrealMCPResult::Error(TEXT("TimelineNotSupported"), TEXT("This Blueprint cannot have timelines"));
	}
	if (!Blueprint->GeneratedClass)
	{
		return FUnrealMCPResult::Error(TEXT("NotCompiled"), TEXT("Blueprint has no generated class; compile it first"));
	}
	UEdGraph* Graph = _BlueprintHandler::FindEventGraph(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	if (!_BlueprintHandler::IsK2Schema(Graph))
	{
		return FUnrealMCPResult::Error(TEXT("GraphNotSupported"), TEXT("Event graph is not a K2 graph"));
	}

	const FString RequestedName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (!RequestedName.IsEmpty())
	{
		FString Code;
		if (!_BlueprintHandler::CheckNewName(Blueprint, RequestedName, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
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

	FVector2D Location = Graph->GetGoodPlaceForNewNode();
	if (bHasX || bHasY)
	{
		Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
	}
	UK2Node_Timeline* Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_Timeline>(
		Graph, Location, EK2NewNodeFlags::None, [](UK2Node_Timeline*) {});
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddTimelineFailed"), TEXT("Failed to create timeline"));
	}
	UTimelineTemplate* Timeline = Blueprint->FindTimelineTemplateByVariableName(Created->TimelineName);
	if (!Timeline)
	{
		if (Created->TimelineName.IsNone())
		{
			Created->TimelineName = FBlueprintEditorUtils::FindUniqueTimelineName(Blueprint);
		}
		Timeline = FBlueprintEditorUtils::AddNewTimeline(Blueprint, Created->TimelineName);
	}
	if (!Timeline)
	{
		FBlueprintEditorUtils::RemoveNode(Blueprint, Created, true);
		return FUnrealMCPResult::Error(TEXT("AddTimelineFailed"), TEXT("Failed to create timeline template"));
	}
	if (!RequestedName.IsEmpty() && Created->TimelineName.ToString() != RequestedName)
	{
		if (!FBlueprintEditorUtils::RenameTimeline(Blueprint, Created->TimelineName, *RequestedName))
		{
			FBlueprintEditorUtils::RemoveNode(Blueprint, Created, true);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Cannot name timeline '%s'"), *RequestedName));
		}
		Timeline = Blueprint->FindTimelineTemplateByVariableName(*RequestedName);
	}
	if (Timeline)
	{
		Timeline->Modify();
		bool bChanged = false;
		if (!_BlueprintHandler::ApplyTimelineSettings(Timeline, Params, bChanged, Error))
		{
			if (UK2Node_Timeline* FailedNode = FBlueprintEditorUtils::FindNodeForTimeline(Blueprint, Timeline))
			{
				FBlueprintEditorUtils::RemoveNode(Blueprint, FailedNode, true);
			}
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		if (UK2Node_Timeline* Node = FBlueprintEditorUtils::FindNodeForTimeline(Blueprint, Timeline))
		{
			Node->ReconstructNode();
		}
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeTimeline(Blueprint, Timeline);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveTimeline(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UTimelineTemplate* Timeline = Blueprint->FindTimelineTemplateByVariableName(*Name);
	if (!Timeline)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("TimelineNotFound"),
			TEXT("timeline"),
			Name,
			FString::Printf(TEXT("Timeline '%s' was not found"), *Name),
			_BlueprintHandler::TimelineNames(Blueprint));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (UK2Node_Timeline* Node = FBlueprintEditorUtils::FindNodeForTimeline(Blueprint, Timeline))
	{
		FBlueprintEditorUtils::RemoveNode(Blueprint, Node, true);
	}
	else
	{
		FBlueprintEditorUtils::RemoveTimeline(Blueprint, Timeline);
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetBoolField(TEXT("removed"), true);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetTimeline(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	UTimelineTemplate* Timeline = Blueprint->FindTimelineTemplateByVariableName(*Name);
	if (!Timeline)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("TimelineNotFound"),
			TEXT("timeline"),
			Name,
			FString::Printf(TEXT("Timeline '%s' was not found"), *Name),
			_BlueprintHandler::TimelineNames(Blueprint));
	}
	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	FString NewName = Name;
	if (bHasNewName && !Params->TryGetStringField(TEXT("new_name"), NewName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name must be a string"));
	}
	NewName = NewName.TrimStartAndEnd();
	const bool bRename = bHasNewName && !NewName.Equals(Name);
	const bool bHasSettings = Params->HasField(TEXT("length")) || Params->HasField(TEXT("length_mode"))
		|| Params->HasField(TEXT("auto_play")) || Params->HasField(TEXT("loop"))
		|| Params->HasField(TEXT("replicated")) || Params->HasField(TEXT("ignore_time_dilation"));
	if (!bRename && !bHasSettings)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one timeline field is required"));
	}
	if (bRename)
	{
		FString Code;
		if (!_BlueprintHandler::CheckNewName(Blueprint, NewName, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bHasSettings)
	{
		Timeline->Modify();
		bool bApplied = false;
		if (!_BlueprintHandler::ApplyTimelineSettings(Timeline, Params, bApplied, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	if (bRename && !FBlueprintEditorUtils::RenameTimeline(Blueprint, *Name, *NewName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Cannot rename timeline to '%s'"), *NewName));
	}
	UTimelineTemplate* Updated = Blueprint->FindTimelineTemplateByVariableName(*(bRename ? NewName : Name));
	if (UK2Node_Timeline* Node = Updated ? FBlueprintEditorUtils::FindNodeForTimeline(Blueprint, Updated) : nullptr)
	{
		Node->ReconstructNode();
	}
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeTimeline(Blueprint, Updated));
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddTimelineTrack(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	UClass* OwnerClass = Blueprint->GeneratedClass;
	if (!OwnerClass)
	{
		return FUnrealMCPResult::Error(TEXT("NotCompiled"), TEXT("Blueprint has no generated class; compile it first"));
	}
	const FString TimelineName = FUnrealMCPUtils::GetStringParam(Params, TEXT("timeline")).TrimStartAndEnd();
	UTimelineTemplate* Timeline = Blueprint->FindTimelineTemplateByVariableName(*TimelineName);
	if (!Timeline)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("TimelineNotFound"),
			TEXT("timeline"),
			TimelineName,
			FString::Printf(TEXT("Timeline '%s' was not found"), *TimelineName),
			_BlueprintHandler::TimelineNames(Blueprint));
	}
	UK2Node_Timeline* TimelineNode = FBlueprintEditorUtils::FindNodeForTimeline(Blueprint, Timeline);
	if (!TimelineNode)
	{
		return FUnrealMCPResult::Error(TEXT("TimelineNodeNotFound"), TEXT("Timeline node was not found"));
	}
	const FString TrackName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (TrackName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (!Timeline->IsNewTrackNameValid(*TrackName))
	{
		return FUnrealMCPResult::Error(TEXT("TrackExists"), FString::Printf(TEXT("Track '%s' already exists"), *TrackName));
	}
	FTTTrackBase::ETrackType TrackType = FTTTrackBase::TT_Event;
	if (!_BlueprintHandler::FindTrackType(FUnrealMCPUtils::GetStringParam(Params, TEXT("type")), TrackType))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("type must be float, vector, linear_color, or event"));
	}
	const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
	bool bHasKeys = false;
	if (!_BlueprintHandler::ReadCurveKeys(Params, Keys, bHasKeys, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bHasCurve = Params->HasField(TEXT("curve"));
	FString CurvePath;
	if (bHasCurve && !Params->TryGetStringField(TEXT("curve"), CurvePath))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("curve must be a string"));
	}
	CurvePath = CurvePath.TrimStartAndEnd();
	if (bHasCurve && CurvePath.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("curve cannot be empty"));
	}
	if (bHasCurve && bHasKeys)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("curve and keys cannot both be set"));
	}
	UCurveBase* ExternalCurve = nullptr;
	if (bHasCurve)
	{
		FString Code;
		if (!_BlueprintHandler::LoadTrackCurve(CurvePath, TrackType, ExternalCurve, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Timeline->Modify();
	TimelineNode->Modify();
	FTTTrackId TrackId;
	TrackId.TrackType = static_cast<int32>(TrackType);
	if (TrackType == FTTTrackBase::TT_Event)
	{
		TrackId.TrackIndex = Timeline->EventTracks.Num();
		FTTEventTrack Track;
		Track.SetTrackName(*TrackName, Timeline);
		if (ExternalCurve)
		{
			Track.CurveKeys = Cast<UCurveFloat>(ExternalCurve);
			Track.bIsExternalCurve = true;
		}
		else
		{
			Track.CurveKeys = NewObject<UCurveFloat>(OwnerClass, NAME_None, RF_Public);
			Track.CurveKeys->bIsEventCurve = true;
		}
		Timeline->EventTracks.Add(Track);
	}
	else if (TrackType == FTTTrackBase::TT_FloatInterp)
	{
		TrackId.TrackIndex = Timeline->FloatTracks.Num();
		FTTFloatTrack Track;
		Track.SetTrackName(*TrackName, Timeline);
		if (ExternalCurve)
		{
			Track.CurveFloat = Cast<UCurveFloat>(ExternalCurve);
			Track.bIsExternalCurve = true;
		}
		else
		{
			Track.CurveFloat = NewObject<UCurveFloat>(OwnerClass, NAME_None, RF_Public);
		}
		Timeline->FloatTracks.Add(Track);
	}
	else if (TrackType == FTTTrackBase::TT_VectorInterp)
	{
		TrackId.TrackIndex = Timeline->VectorTracks.Num();
		FTTVectorTrack Track;
		Track.SetTrackName(*TrackName, Timeline);
		if (ExternalCurve)
		{
			Track.CurveVector = Cast<UCurveVector>(ExternalCurve);
			Track.bIsExternalCurve = true;
		}
		else
		{
			Track.CurveVector = NewObject<UCurveVector>(OwnerClass, NAME_None, RF_Public);
		}
		Timeline->VectorTracks.Add(Track);
	}
	else
	{
		TrackId.TrackIndex = Timeline->LinearColorTracks.Num();
		FTTLinearColorTrack Track;
		Track.SetTrackName(*TrackName, Timeline);
		if (ExternalCurve)
		{
			Track.CurveLinearColor = Cast<UCurveLinearColor>(ExternalCurve);
			Track.bIsExternalCurve = true;
		}
		else
		{
			Track.CurveLinearColor = NewObject<UCurveLinearColor>(OwnerClass, NAME_None, RF_Public);
		}
		Timeline->LinearColorTracks.Add(Track);
	}
	Timeline->AddDisplayTrack(TrackId);

	_BlueprintHandler::TimelineTrackRef TrackRef;
	if (!_BlueprintHandler::FindTimelineTrack(Timeline, *TrackName, TrackRef))
	{
		return FUnrealMCPResult::Error(TEXT("AddTrackFailed"), TEXT("Failed to add timeline track"));
	}
	if (bHasKeys && !_BlueprintHandler::ApplyTrackKeys(Timeline, TrackRef, *Keys, Error))
	{
		if (TrackRef.DisplayIndex != INDEX_NONE)
		{
			Timeline->RemoveDisplayTrack(TrackRef.DisplayIndex);
		}
		if (TrackRef.Type == FTTTrackBase::TT_Event)
		{
			Timeline->EventTracks.RemoveAt(TrackRef.Index);
		}
		else if (TrackRef.Type == FTTTrackBase::TT_FloatInterp)
		{
			Timeline->FloatTracks.RemoveAt(TrackRef.Index);
		}
		else if (TrackRef.Type == FTTTrackBase::TT_VectorInterp)
		{
			Timeline->VectorTracks.RemoveAt(TrackRef.Index);
		}
		else
		{
			Timeline->LinearColorTracks.RemoveAt(TrackRef.Index);
		}
		const bool bExternal = Error.Contains(TEXT("External"));
		return FUnrealMCPResult::Error(bExternal ? TEXT("ExternalCurveNotSupported") : TEXT("InvalidRequest"), Error);
	}
	TimelineNode->ReconstructNode();
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeTimelineTrack(TrackRef, Timeline));
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleRemoveTimelineTrack(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString TimelineName = FUnrealMCPUtils::GetStringParam(Params, TEXT("timeline")).TrimStartAndEnd();
	UTimelineTemplate* Timeline = Blueprint->FindTimelineTemplateByVariableName(*TimelineName);
	if (!Timeline)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("TimelineNotFound"),
			TEXT("timeline"),
			TimelineName,
			FString::Printf(TEXT("Timeline '%s' was not found"), *TimelineName),
			_BlueprintHandler::TimelineNames(Blueprint));
	}
	const FString TrackName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	_BlueprintHandler::TimelineTrackRef TrackRef;
	if (!_BlueprintHandler::FindTimelineTrack(Timeline, *TrackName, TrackRef))
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("TrackNotFound"),
			TEXT("timeline track"),
			TrackName,
			FString::Printf(TEXT("Track '%s' was not found"), *TrackName),
			_BlueprintHandler::TrackNames(Timeline));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Timeline->Modify();
	if (TrackRef.DisplayIndex != INDEX_NONE)
	{
		Timeline->RemoveDisplayTrack(TrackRef.DisplayIndex);
	}
	if (TrackRef.Type == FTTTrackBase::TT_Event)
	{
		Timeline->EventTracks.RemoveAt(TrackRef.Index);
	}
	else if (TrackRef.Type == FTTTrackBase::TT_FloatInterp)
	{
		Timeline->FloatTracks.RemoveAt(TrackRef.Index);
	}
	else if (TrackRef.Type == FTTTrackBase::TT_VectorInterp)
	{
		Timeline->VectorTracks.RemoveAt(TrackRef.Index);
	}
	else
	{
		Timeline->LinearColorTracks.RemoveAt(TrackRef.Index);
	}
	if (UK2Node_Timeline* Node = FBlueprintEditorUtils::FindNodeForTimeline(Blueprint, Timeline))
	{
		Node->ReconstructNode();
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), TrackName);
	Payload->SetBoolField(TEXT("removed"), true);
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleSetTimelineTrack(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	const FString TimelineName = FUnrealMCPUtils::GetStringParam(Params, TEXT("timeline")).TrimStartAndEnd();
	UTimelineTemplate* Timeline = Blueprint->FindTimelineTemplateByVariableName(*TimelineName);
	if (!Timeline)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("TimelineNotFound"),
			TEXT("timeline"),
			TimelineName,
			FString::Printf(TEXT("Timeline '%s' was not found"), *TimelineName),
			_BlueprintHandler::TimelineNames(Blueprint));
	}
	const FString TrackName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	_BlueprintHandler::TimelineTrackRef TrackRef;
	if (!_BlueprintHandler::FindTimelineTrack(Timeline, *TrackName, TrackRef) || !TrackRef.Track)
	{
		return FUnrealMCPUtils::NotFoundError(
			TEXT("TrackNotFound"),
			TEXT("timeline track"),
			TrackName,
			FString::Printf(TEXT("Track '%s' was not found"), *TrackName),
			_BlueprintHandler::TrackNames(Timeline));
	}
	const bool bHasNewName = Params->HasField(TEXT("new_name"));
	FString NewName = TrackName;
	if (bHasNewName && !Params->TryGetStringField(TEXT("new_name"), NewName))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name must be a string"));
	}
	NewName = NewName.TrimStartAndEnd();
	const bool bRename = bHasNewName && !NewName.Equals(TrackName);
	const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
	bool bHasKeys = false;
	if (!_BlueprintHandler::ReadCurveKeys(Params, Keys, bHasKeys, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bHasCurve = Params->HasField(TEXT("curve"));
	FString CurvePath;
	if (bHasCurve && !Params->TryGetStringField(TEXT("curve"), CurvePath))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("curve must be a string"));
	}
	CurvePath = CurvePath.TrimStartAndEnd();
	const bool bUseExternal = bHasCurve && !CurvePath.IsEmpty();
	const bool bUseInternal = bHasCurve && CurvePath.IsEmpty();
	if (!bRename && !bHasKeys && !bHasCurve)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name, keys, or curve is required"));
	}
	if (bUseExternal && bHasKeys)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("curve and keys cannot both be set"));
	}
	if (bRename && !Timeline->IsNewTrackNameValid(*NewName))
	{
		return FUnrealMCPResult::Error(TEXT("TrackExists"), FString::Printf(TEXT("Track '%s' already exists"), *NewName));
	}
	if (bHasKeys && TrackRef.Track->bIsExternalCurve && !bUseInternal)
	{
		return FUnrealMCPResult::Error(TEXT("ExternalCurveNotSupported"), TEXT("External curves cannot be edited"));
	}
	UCurveBase* ExternalCurve = nullptr;
	if (bUseExternal)
	{
		FString Code;
		if (!_BlueprintHandler::LoadTrackCurve(CurvePath, TrackRef.Type, ExternalCurve, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	if (bUseInternal && TrackRef.Track->bIsExternalCurve && !Blueprint->GeneratedClass)
	{
		return FUnrealMCPResult::Error(TEXT("NotCompiled"), TEXT("Blueprint has no generated class; compile it first"));
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Timeline->Modify();
	if (bRename)
	{
		TrackRef.Track->SetTrackName(*NewName, Timeline);
	}
	if (!_BlueprintHandler::FindTimelineTrack(Timeline, *(bRename ? NewName : TrackName), TrackRef))
	{
		const FString RequestedTrack = bRename ? NewName : TrackName;
		return FUnrealMCPUtils::NotFoundError(
			TEXT("TrackNotFound"),
			TEXT("timeline track"),
			RequestedTrack,
			TEXT("Track was not found after rename"),
			_BlueprintHandler::TrackNames(Timeline));
	}
	if (bUseExternal)
	{
		_BlueprintHandler::AssignTrackCurve(Timeline, TrackRef, ExternalCurve, true);
	}
	else if (bUseInternal && !_BlueprintHandler::CopyTrackToInternalCurve(Blueprint->GeneratedClass, Timeline, TrackRef, Error))
	{
		return FUnrealMCPResult::Error(TEXT("NotCompiled"), Error);
	}
	if (bHasKeys && !_BlueprintHandler::ApplyTrackKeys(Timeline, TrackRef, *Keys, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (UK2Node_Timeline* Node = FBlueprintEditorUtils::FindNodeForTimeline(Blueprint, Timeline))
	{
		Node->ReconstructNode();
	}
	return FinishBlueprintWrite(Blueprint, Params, _BlueprintHandler::DescribeTimelineTrack(TrackRef, Timeline));
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListInputActions(const TSharedPtr<FJsonObject>& Params) const
{
	TArray<FName> Names;
	GetDefault<UInputSettings>()->GetActionNames(Names);
	TArray<TSharedPtr<FJsonValue>> Actions;
	for (const FName& Name : Names)
	{
		Actions.Add(MakeShareable(new FJsonValueString(Name.ToString())));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("actions"), Actions);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("actions"), Params);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListInputAxes(const TSharedPtr<FJsonObject>& Params) const
{
	TArray<FName> Names;
	GetDefault<UInputSettings>()->GetAxisNames(Names);
	TArray<TSharedPtr<FJsonValue>> Axes;
	for (const FName& Name : Names)
	{
		Axes.Add(MakeShareable(new FJsonValueString(Name.ToString())));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("axes"), Axes);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("axes"), Params);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddInputAction(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!Blueprint->ParentClass || !Blueprint->ParentClass->IsChildOf(AActor::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InputNotSupported"), TEXT("Input events require an Actor Blueprint"));
	}
	const FString ActionName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (ActionName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	TArray<FName> Names;
	GetDefault<UInputSettings>()->GetActionNames(Names);
	if (!_BlueprintHandler::InputNameExists(Names, *ActionName))
	{
		TArray<FString> ActionNames;
		for (const FName& Name : Names)
		{
			ActionNames.Add(Name.ToString());
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("InputNotFound"),
			TEXT("input action"),
			ActionName,
			FString::Printf(TEXT("Input action '%s' was not found"), *ActionName),
			ActionNames);
	}
	if (_BlueprintHandler::HasInputAction(Blueprint, *ActionName))
	{
		return FUnrealMCPResult::Error(TEXT("EventAlreadyBound"), FString::Printf(TEXT("Input action '%s' is already placed"), *ActionName));
	}
	UEdGraph* Graph = _BlueprintHandler::FindEventGraph(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	bool bHasConsume = false;
	bool bConsume = false;
	bool bHasPaused = false;
	bool bPaused = false;
	bool bHasOverride = false;
	bool bOverride = false;
	bool bHasX = false;
	bool bHasY = false;
	double X = 0.0;
	double Y = 0.0;
	if (!_BlueprintHandler::ReadInputFlags(Params, bHasConsume, bConsume, bHasPaused, bPaused, bHasOverride, bOverride, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FVector2D Location = Graph->GetGoodPlaceForNewNode();
	if (bHasX || bHasY)
	{
		Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
	}
	const FName Action(*ActionName);
	UK2Node_InputAction* Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_InputAction>(
		Graph,
		Location,
		EK2NewNodeFlags::None,
		[Action, bHasConsume, bConsume, bHasPaused, bPaused, bHasOverride, bOverride](UK2Node_InputAction* NewInstance)
		{
			NewInstance->InputActionName = Action;
			if (bHasConsume)
			{
				NewInstance->bConsumeInput = bConsume ? 1 : 0;
			}
			if (bHasPaused)
			{
				NewInstance->bExecuteWhenPaused = bPaused ? 1 : 0;
			}
			if (bHasOverride)
			{
				NewInstance->bOverrideParentBinding = bOverride ? 1 : 0;
			}
		});
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddEventFailed"), TEXT("Failed to add input action"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddInputAxis(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!Blueprint->ParentClass || !Blueprint->ParentClass->IsChildOf(AActor::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InputNotSupported"), TEXT("Input events require an Actor Blueprint"));
	}
	const FString AxisName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (AxisName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	TArray<FName> Names;
	GetDefault<UInputSettings>()->GetAxisNames(Names);
	if (!_BlueprintHandler::InputNameExists(Names, *AxisName))
	{
		TArray<FString> AxisNames;
		for (const FName& Name : Names)
		{
			AxisNames.Add(Name.ToString());
		}
		return FUnrealMCPUtils::NotFoundError(
			TEXT("InputNotFound"),
			TEXT("input axis"),
			AxisName,
			FString::Printf(TEXT("Input axis '%s' was not found"), *AxisName),
			AxisNames);
	}
	if (_BlueprintHandler::HasInputAxis(Blueprint, *AxisName))
	{
		return FUnrealMCPResult::Error(TEXT("EventAlreadyBound"), FString::Printf(TEXT("Input axis '%s' is already placed"), *AxisName));
	}
	UEdGraph* Graph = _BlueprintHandler::FindEventGraph(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	bool bHasConsume = false;
	bool bConsume = false;
	bool bHasPaused = false;
	bool bPaused = false;
	bool bHasOverride = false;
	bool bOverride = false;
	bool bHasX = false;
	bool bHasY = false;
	double X = 0.0;
	double Y = 0.0;
	if (!_BlueprintHandler::ReadInputFlags(Params, bHasConsume, bConsume, bHasPaused, bPaused, bHasOverride, bOverride, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FVector2D Location = Graph->GetGoodPlaceForNewNode();
	if (bHasX || bHasY)
	{
		Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
	}
	const FName Axis(*AxisName);
	UK2Node_InputAxisEvent* Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_InputAxisEvent>(
		Graph,
		Location,
		EK2NewNodeFlags::None,
		[Axis, bHasConsume, bConsume, bHasPaused, bPaused, bHasOverride, bOverride](UK2Node_InputAxisEvent* NewInstance)
		{
			NewInstance->Initialize(Axis);
			if (bHasConsume)
			{
				NewInstance->bConsumeInput = bConsume ? 1 : 0;
			}
			if (bHasPaused)
			{
				NewInstance->bExecuteWhenPaused = bPaused ? 1 : 0;
			}
			if (bHasOverride)
			{
				NewInstance->bOverrideParentBinding = bOverride ? 1 : 0;
			}
		});
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddEventFailed"), TEXT("Failed to add input axis"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListActorEvents(const TSharedPtr<FJsonObject>& Params) const
{
	AActor* Actor = nullptr;
	const FUnrealMCPResult Resolved = _BlueprintHandler::ResolveLoadedActor(Params, Actor);
	if (!Resolved.bOk)
	{
		return Resolved;
	}
	TArray<TSharedPtr<FJsonValue>> Events;
	for (TFieldIterator<FMulticastDelegateProperty> It(Actor->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		FMulticastDelegateProperty* Delegate = *It;
		if (!Delegate || !Delegate->HasAnyPropertyFlags(CPF_BlueprintAssignable) || !Delegate->SignatureFunction)
		{
			continue;
		}
		const UK2Node_ActorBoundEvent* Bound = FKismetEditorUtilities::FindBoundEventForActor(Actor, Delegate->GetFName());
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("delegate"), Delegate->GetName());
		const UClass* Owner = Delegate->GetOwnerClass();
		Json->SetStringField(TEXT("class"), Owner ? Owner->GetPathName() : Actor->GetClass()->GetPathName());
		TArray<TSharedPtr<FJsonValue>> Parameters;
		TArray<TSharedPtr<FJsonValue>> Returns;
		_BlueprintHandler::AppendFunctionParms(Delegate->SignatureFunction, Parameters, Returns);
		Json->SetArrayField(TEXT("parameters"), Parameters);
		Json->SetBoolField(TEXT("bound"), Bound != nullptr);
		Json->SetStringField(TEXT("guid"), Bound ? Bound->NodeGuid.ToString() : FString());
		Events.Add(MakeShareable(new FJsonValueObject(Json)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("actor"), Actor->GetName());
	Payload->SetStringField(TEXT("label"), Actor->GetActorLabel());
	Payload->SetArrayField(TEXT("events"), Events);
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("events"), Params);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleListInputKeys(const TSharedPtr<FJsonObject>& Params) const
{
	TArray<FKey> AllKeys;
	EKeys::GetAllKeys(AllKeys);
	TArray<TSharedPtr<FJsonValue>> Keys;
	for (const FKey& Key : AllKeys)
	{
		if (Key.IsBindableInBlueprints() && !Key.IsAnalog())
		{
			Keys.Add(MakeShareable(new FJsonValueString(Key.GetFName().ToString())));
		}
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("keys"), Keys);
	return FUnrealMCPResult::Ok(Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddInputKey(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!Blueprint->ParentClass || !Blueprint->ParentClass->IsChildOf(AActor::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InputNotSupported"), TEXT("Input events require an Actor Blueprint"));
	}
	const FString KeyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("key")).TrimStartAndEnd();
	if (KeyName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("key is required"));
	}
	const FKey Key(*KeyName);
	if (!Key.IsValid() || !Key.IsBindableInBlueprints() || Key.IsAnalog())
	{
		return FUnrealMCPResult::Error(TEXT("InputNotFound"), FString::Printf(TEXT("Input key '%s' was not found"), *KeyName));
	}
	bool bHasControl = false;
	bool bControl = false;
	bool bHasAlt = false;
	bool bAlt = false;
	bool bHasShift = false;
	bool bShift = false;
	bool bHasCommand = false;
	bool bCommand = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("control"), bHasControl, bControl, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("alt"), bHasAlt, bAlt, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("shift"), bHasShift, bShift, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("command"), bHasCommand, bCommand, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bWantControl = bHasControl && bControl;
	const bool bWantAlt = bHasAlt && bAlt;
	const bool bWantShift = bHasShift && bShift;
	const bool bWantCommand = bHasCommand && bCommand;
	TArray<UK2Node_InputKey*> Existing;
	FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_InputKey>(Blueprint, Existing);
	for (const UK2Node_InputKey* Node : Existing)
	{
		if (Node && Node->InputKey == Key
			&& static_cast<bool>(Node->bControl) == bWantControl
			&& static_cast<bool>(Node->bAlt) == bWantAlt
			&& static_cast<bool>(Node->bShift) == bWantShift
			&& static_cast<bool>(Node->bCommand) == bWantCommand)
		{
			return FUnrealMCPResult::Error(TEXT("EventAlreadyBound"), FString::Printf(TEXT("Input key '%s' is already placed"), *KeyName));
		}
	}
	UEdGraph* Graph = _BlueprintHandler::FindEventGraph(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	bool bHasConsume = false;
	bool bConsume = false;
	bool bHasPaused = false;
	bool bPaused = false;
	bool bHasOverride = false;
	bool bOverride = false;
	bool bHasX = false;
	bool bHasY = false;
	double X = 0.0;
	double Y = 0.0;
	if (!_BlueprintHandler::ReadInputFlags(Params, bHasConsume, bConsume, bHasPaused, bPaused, bHasOverride, bOverride, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FVector2D Location = Graph->GetGoodPlaceForNewNode();
	if (bHasX || bHasY)
	{
		Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
	}
	UK2Node_InputKey* Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_InputKey>(
		Graph,
		Location,
		EK2NewNodeFlags::None,
		[Key, bWantControl, bWantAlt, bWantShift, bWantCommand, bHasConsume, bConsume, bHasPaused, bPaused, bHasOverride, bOverride](UK2Node_InputKey* NewInstance)
		{
			NewInstance->InputKey = Key;
			NewInstance->bControl = bWantControl ? 1 : 0;
			NewInstance->bAlt = bWantAlt ? 1 : 0;
			NewInstance->bShift = bWantShift ? 1 : 0;
			NewInstance->bCommand = bWantCommand ? 1 : 0;
			if (bHasConsume)
			{
				NewInstance->bConsumeInput = bConsume ? 1 : 0;
			}
			if (bHasPaused)
			{
				NewInstance->bExecuteWhenPaused = bPaused ? 1 : 0;
			}
			if (bHasOverride)
			{
				NewInstance->bOverrideParentBinding = bOverride ? 1 : 0;
			}
		});
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddEventFailed"), TEXT("Failed to add input key"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}


FUnrealMCPResult FUnrealMCPBlueprintHandler::HandleAddInputTouch(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UBlueprint* Blueprint = LoadBlueprint(Params, Error);
	if (!Blueprint)
	{
		return LoadFailed(Error);
	}
	if (!Blueprint->ParentClass || !Blueprint->ParentClass->IsChildOf(AActor::StaticClass()))
	{
		return FUnrealMCPResult::Error(TEXT("InputNotSupported"), TEXT("Input events require an Actor Blueprint"));
	}
	TArray<UK2Node_InputTouch*> Existing;
	FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_InputTouch>(Blueprint, Existing);
	if (Existing.Num() > 0)
	{
		return FUnrealMCPResult::Error(TEXT("EventAlreadyBound"), TEXT("An input touch node is already placed"));
	}
	UEdGraph* Graph = _BlueprintHandler::FindEventGraph(Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	if (!Graph)
	{
		return _BlueprintHandler::GraphNotFoundError(
			Blueprint, FUnrealMCPUtils::GetStringParam(Params, TEXT("graph")), Error);
	}
	bool bHasConsume = false;
	bool bConsume = false;
	bool bHasPaused = false;
	bool bPaused = false;
	bool bHasOverride = false;
	bool bOverride = false;
	bool bHasX = false;
	bool bHasY = false;
	double X = 0.0;
	double Y = 0.0;
	if (!_BlueprintHandler::ReadInputFlags(Params, bHasConsume, bConsume, bHasPaused, bPaused, bHasOverride, bOverride, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("x"), bHasX, X, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("y"), bHasY, Y, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!FUnrealMCPUtils::CheckoutPackage(Blueprint->GetOutermost(), Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FVector2D Location = Graph->GetGoodPlaceForNewNode();
	if (bHasX || bHasY)
	{
		Location = FVector2D(bHasX ? X : 0.0, bHasY ? Y : 0.0);
	}
	UK2Node_InputTouch* Created = FEdGraphSchemaAction_K2NewNode::SpawnNode<UK2Node_InputTouch>(
		Graph,
		Location,
		EK2NewNodeFlags::None,
		[bHasConsume, bConsume, bHasPaused, bPaused, bHasOverride, bOverride](UK2Node_InputTouch* NewInstance)
		{
			if (bHasConsume)
			{
				NewInstance->bConsumeInput = bConsume ? 1 : 0;
			}
			if (bHasPaused)
			{
				NewInstance->bExecuteWhenPaused = bPaused ? 1 : 0;
			}
			if (bHasOverride)
			{
				NewInstance->bOverrideParentBinding = bOverride ? 1 : 0;
			}
		});
	if (!Created)
	{
		return FUnrealMCPResult::Error(TEXT("AddEventFailed"), TEXT("Failed to add input touch"));
	}
	TSharedPtr<FJsonObject> Payload = _BlueprintHandler::DescribeNode(Created);
	Payload->SetStringField(TEXT("graph"), Graph->GetName());
	return FinishBlueprintWrite(Blueprint, Params, Payload);
}
