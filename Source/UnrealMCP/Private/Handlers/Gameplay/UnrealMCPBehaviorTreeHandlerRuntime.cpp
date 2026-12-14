// Methods split out of UnrealMCPBehaviorTreeHandler.cpp as an independent translation unit.
#include "Handlers/Gameplay/UnrealMCPBehaviorTreeHandler.h"

#include "AIGraph.h"
#include "AIGraphTypes.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "BehaviorTree/BehaviorTree.h"
#include "BehaviorTree/BlackboardData.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_NativeEnum.h"
#include "BehaviorTree/BehaviorTreeTypes.h"
#include "BehaviorTree/BTCompositeNode.h"
#include "BehaviorTree/BTDecorator.h"
#include "BehaviorTree/BTNode.h"
#include "BehaviorTree/BTService.h"
#include "BehaviorTree/BTTaskNode.h"
#include "BehaviorTree/BehaviorTreeComponent.h"
#include "BehaviorTree/BlackboardComponent.h"
#include "BrainComponent.h"
#include "BehaviorTree/Composites/BTComposite_SimpleParallel.h"
#include "BehaviorTree/Tasks/BTTask_RunBehavior.h"
#include "BehaviorTreeEditorModule.h"
#include "BehaviorTreeEditorTypes.h"
#include "BehaviorTreeGraph.h"
#include "BehaviorTreeGraphNode.h"
#include "BehaviorTreeGraphNode_Composite.h"
#include "BehaviorTreeGraphNode_CompositeDecorator.h"
#include "BehaviorTreeGraphNode_Decorator.h"
#include "BehaviorTreeGraphNode_Root.h"
#include "BehaviorTreeGraphNode_Service.h"
#include "BehaviorTreeGraphNode_SimpleParallel.h"
#include "BehaviorTreeGraphNode_SubtreeTask.h"
#include "BehaviorTreeGraphNode_Task.h"
#include "BehaviorTreeDecoratorGraphNode.h"
#include "BehaviorTreeDecoratorGraphNode_Decorator.h"
#include "BehaviorTreeDecoratorGraphNode_Logic.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphSchema_BehaviorTree.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Templates/Function.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"
#include "Utils/UnrealMCPUtils.h"
#include "Handlers/Gameplay/UnrealMCPBehaviorTreeHandlerShared.h"

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleGetRuntime(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* PlayWorld = GEditor ? GEditor->PlayWorld : nullptr;
	if (!PlayWorld)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotPlaying"), TEXT("No Play-In-Editor session is running"));
	}

	const FString TreeFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("tree")).TrimStartAndEnd();
	const FString OwnerFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("owner")).TrimStartAndEnd();
	const FString ClassFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_name")).TrimStartAndEnd();
	const bool bIncludeBlackboard = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_blackboard"), true);
	const bool bIncludeStopped = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_stopped"), false);
	int32 MaxComponents = 50;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_components"), 50, 1, 200, MaxComponents, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 MaxKeys = 100;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_keys"), 100, 0, 500, MaxKeys, ParamReadError1))
	{
		return ParamReadError1;
	}
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError2))
	{
		return ParamReadError2;
	}
	const double Started = FPlatformTime::Seconds();
	const double Deadline = Started + MaxSeconds;

	TArray<TSharedPtr<FJsonValue>> Components;
	int32 ScannedActors = 0;
	bool bTruncated = false;
	FString StoppedReason;

	for (TActorIterator<AActor> It(PlayWorld); It; ++It)
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			bTruncated = true;
			StoppedReason = TEXT("time");
			break;
		}
		if (Components.Num() >= MaxComponents)
		{
			bTruncated = true;
			StoppedReason = TEXT("components");
			break;
		}
		AActor* Actor = *It;
		if (!Actor)
		{
			continue;
		}
		++ScannedActors;
		if (!_BehaviorTreeHandler::RuntimeOwnerMatches(Actor, OwnerFilter, ClassFilter))
		{
			continue;
		}
		TArray<UBehaviorTreeComponent*> ActorComponents;
		Actor->GetComponents<UBehaviorTreeComponent>(ActorComponents);
		for (UBehaviorTreeComponent* Component : ActorComponents)
		{
			if (!Component)
			{
				continue;
			}
			if (Components.Num() >= MaxComponents)
			{
				bTruncated = true;
				StoppedReason = TEXT("components");
				break;
			}
			UBehaviorTree* RootTree = Component->GetRootTree();
			UBehaviorTree* CurrentTree = Component->GetCurrentTree();
			const FString RootTreePath = RootTree ? RootTree->GetPathName() : FString();
			const FString CurrentTreePath = CurrentTree ? CurrentTree->GetPathName() : FString();
			if (!_BehaviorTreeHandler::RuntimeTreeMatches(Component, TreeFilter))
			{
				continue;
			}
			const bool bRunning = Component->IsRunning();
			if (!bRunning && !bIncludeStopped)
			{
				continue;
			}

			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetObjectField(TEXT("owner"), _BehaviorTreeHandler::RuntimeOwnerJson(Actor));
			Row->SetStringField(TEXT("component_class"), Component->GetClass()->GetPathName());
			Row->SetNumberField(TEXT("world_time"), PlayWorld->GetTimeSeconds());
			Row->SetStringField(TEXT("tree"), CurrentTreePath);
			Row->SetStringField(TEXT("root_tree"), RootTreePath);
			Row->SetBoolField(TEXT("running"), bRunning);
			Row->SetBoolField(TEXT("paused"), Component->IsPaused());
			Row->SetNumberField(TEXT("active_instance_idx"), Component->GetActiveInstanceIdx());

			TSharedPtr<FJsonObject> ActiveNode = MakeShared<FJsonObject>();
			if (const UBTNode* Node = Component->GetActiveNode())
			{
				ActiveNode->SetStringField(TEXT("class"), Node->GetClass()->GetPathName());
				ActiveNode->SetStringField(TEXT("name"), Node->GetNodeName());
				ActiveNode->SetNumberField(TEXT("execution_index"), Node->GetExecutionIndex());
				ActiveNode->SetStringField(TEXT("description"), Node->GetStaticDescription());
			}
			Row->SetObjectField(TEXT("active_node"), ActiveNode);

			FString DebugInfo = Component->GetDebugInfoString();
			const bool bDebugTruncated = DebugInfo.Len() > 4096;
			if (bDebugTruncated)
			{
				DebugInfo = DebugInfo.Left(4096);
			}
			Row->SetStringField(TEXT("debug_info"), DebugInfo);
			Row->SetBoolField(TEXT("debug_info_truncated"), bDebugTruncated);

			if (bIncludeBlackboard)
			{
				TSharedPtr<FJsonObject> BlackboardJson = MakeShared<FJsonObject>();
				const UBlackboardComponent* BlackboardComponent = Component->GetBlackboardComponent();
				const UBlackboardData* BlackboardAsset =
					BlackboardComponent ? BlackboardComponent->GetBlackboardAsset() : nullptr;
				if (BlackboardAsset && BlackboardComponent)
				{
					BlackboardJson->SetStringField(TEXT("asset"), BlackboardAsset->GetPathName());
					TArray<TSharedPtr<FJsonValue>> Keys;
					const int32 KeyCount = BlackboardAsset->GetNumKeys();
					const int32 KeyLimit = MaxKeys == 0 ? KeyCount : FMath::Min(KeyCount, MaxKeys);
					for (int32 KeyIndex = 0; KeyIndex < KeyLimit; ++KeyIndex)
					{
						const FBlackboardEntry* Entry =
							BlackboardAsset->GetKey(static_cast<FBlackboard::FKey>(KeyIndex));
						if (!Entry)
						{
							continue;
						}
						TSharedPtr<FJsonObject> KeyRow = MakeShared<FJsonObject>();
						KeyRow->SetNumberField(TEXT("id"), KeyIndex);
						KeyRow->SetStringField(TEXT("name"), Entry->EntryName.ToString());
						KeyRow->SetStringField(
							TEXT("type"),
							Entry->KeyType ? Entry->KeyType->GetClass()->GetName() : FString());
						KeyRow->SetStringField(
							TEXT("value"),
							BlackboardComponent->DescribeKeyValue(
								Entry->EntryName, EBlackboardDescription::OnlyValue));
						FString ValueAlias;
						TSharedPtr<FJsonValue> TypedValue = _BehaviorTreeHandler::BlackboardValueJson(
							BlackboardComponent, Entry, ValueAlias);
						if (TypedValue.IsValid())
						{
							KeyRow->SetStringField(TEXT("value_type"), ValueAlias);
							KeyRow->SetField(TEXT("value_json"), TypedValue);
						}
						Keys.Add(MakeShared<FJsonValueObject>(KeyRow));
					}
					BlackboardJson->SetArrayField(TEXT("keys"), Keys);
					BlackboardJson->SetBoolField(TEXT("keys_truncated"), KeyLimit < KeyCount);
				}
				Row->SetObjectField(TEXT("blackboard"), BlackboardJson);
			}

			Components.Add(MakeShared<FJsonValueObject>(Row));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("playing"), true);
	Payload->SetStringField(TEXT("world"), PlayWorld->GetName());
	Payload->SetNumberField(TEXT("total"), Components.Num());
	Payload->SetNumberField(TEXT("count"), Components.Num());
	Payload->SetBoolField(TEXT("truncated"), bTruncated);
	Payload->SetBoolField(TEXT("total_exact"), !bTruncated);
	Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	Payload->SetNumberField(TEXT("scanned_actors"), ScannedActors);
	Payload->SetNumberField(
		TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	Payload->SetArrayField(TEXT("components"), Components);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPBehaviorTreeHandler::HandleSetRuntimeBlackboard(
	const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* PlayWorld = GEditor ? GEditor->PlayWorld : nullptr;
	if (!PlayWorld)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotPlaying"), TEXT("No Play-In-Editor session is running"));
	}

	const FString Key = FUnrealMCPUtils::GetStringParam(Params, TEXT("key")).TrimStartAndEnd();
	if (Key.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("key is required"));
	}
	const bool bClear = FUnrealMCPUtils::GetBoolParam(Params, TEXT("clear"), false);
	const TSharedPtr<FJsonValue> ValueField = Params->TryGetField(TEXT("value"));
	const bool bHasValue = ValueField.IsValid() && ValueField->Type != EJson::Null;
	if (bClear && bHasValue)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("pass either value or clear=true, not both"));
	}
	if (!bClear && !bHasValue)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("value is required unless clear=true"));
	}

	const FString TreeFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("tree")).TrimStartAndEnd();
	const FString OwnerFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("owner")).TrimStartAndEnd();
	const FString ClassFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_name")).TrimStartAndEnd();
	int32 MaxComponents = 200;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_components"), 200, 1, 200, MaxComponents, ParamReadError0))
	{
		return ParamReadError0;
	}
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double Started = FPlatformTime::Seconds();
	const double Deadline = Started + MaxSeconds;

	struct FTarget
	{
		AActor* Actor = nullptr;
		UBehaviorTreeComponent* Component = nullptr;
	};
	TArray<FTarget> Matches;
	int32 ScannedActors = 0;
	bool bTruncated = false;
	FString StoppedReason;

	for (TActorIterator<AActor> It(PlayWorld); It; ++It)
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			bTruncated = true;
			StoppedReason = TEXT("time");
			break;
		}
		if (Matches.Num() >= MaxComponents)
		{
			bTruncated = true;
			StoppedReason = TEXT("components");
			break;
		}
		AActor* Actor = *It;
		if (!Actor)
		{
			continue;
		}
		++ScannedActors;
		if (!_BehaviorTreeHandler::RuntimeOwnerMatches(Actor, OwnerFilter, ClassFilter))
		{
			continue;
		}
		TArray<UBehaviorTreeComponent*> ActorComponents;
		Actor->GetComponents<UBehaviorTreeComponent>(ActorComponents);
		for (UBehaviorTreeComponent* Component : ActorComponents)
		{
			if (!Component || !_BehaviorTreeHandler::RuntimeTreeMatches(Component, TreeFilter))
			{
				continue;
			}
			FTarget Target;
			Target.Actor = Actor;
			Target.Component = Component;
			Matches.Add(Target);
			if (Matches.Num() >= 6)
			{
				break;
			}
		}
		if (Matches.Num() >= 6)
		{
			break;
		}
	}

	if (Matches.Num() == 0)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("scanned_actors"), ScannedActors);
		Details->SetBoolField(TEXT("truncated"), bTruncated);
		Details->SetStringField(TEXT("stopped_reason"), StoppedReason);
		return FUnrealMCPResult::Error(
			TEXT("TargetNotFound"),
			TEXT("No running Behavior Tree component matches the filters"),
			Details);
	}
	if (Matches.Num() > 1)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetNumberField(TEXT("match_count"), Matches.Num());
		Details->SetBoolField(TEXT("truncated"), bTruncated);
		Details->SetStringField(TEXT("stopped_reason"), StoppedReason);
		TArray<TSharedPtr<FJsonValue>> Candidates;
		for (int32 Index = 0; Index < FMath::Min(Matches.Num(), 5); ++Index)
		{
			Candidates.Add(MakeShared<FJsonValueObject>(
				_BehaviorTreeHandler::RuntimeCandidateJson(Matches[Index].Actor, Matches[Index].Component)));
		}
		Details->SetArrayField(TEXT("candidates"), Candidates);
		return FUnrealMCPResult::Error(
			TEXT("AmbiguousTarget"),
			TEXT("More than one Behavior Tree component matches the filters"),
			Details);
	}

	AActor* Actor = Matches[0].Actor;
	UBehaviorTreeComponent* Component = Matches[0].Component;
	UBlackboardComponent* BlackboardComponent = Component->GetBlackboardComponent();
	UBlackboardData* BlackboardAsset =
		BlackboardComponent ? BlackboardComponent->GetBlackboardAsset() : nullptr;
	if (!BlackboardComponent || !BlackboardAsset)
	{
		return FUnrealMCPResult::Error(
			TEXT("NoBlackboard"), TEXT("The matched Behavior Tree component has no blackboard"));
	}

	const FBlackboard::FKey KeyID = BlackboardAsset->GetKeyID(FName(*Key));
	if (KeyID == FBlackboard::InvalidKey)
	{
		TArray<FString> KeyNames;
		for (int32 KeyIndex = 0; KeyIndex < BlackboardAsset->GetNumKeys(); ++KeyIndex)
		{
			const FBlackboardEntry* Entry =
				BlackboardAsset->GetKey(static_cast<FBlackboard::FKey>(KeyIndex));
			if (Entry)
			{
				KeyNames.Add(Entry->EntryName.ToString());
			}
		}
		return FUnrealMCPResult::Error(
			TEXT("KeyNotFound"),
			FString::Printf(TEXT("Blackboard key '%s' not found"), *Key),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("blackboard_key"), Key,
				FUnrealMCPUtils::SuggestNameMatches(KeyNames, Key)));
	}
	const FBlackboardEntry* Entry = BlackboardAsset->GetKey(KeyID);
	if (!Entry || !Entry->KeyType)
	{
		return FUnrealMCPResult::Error(
			TEXT("NoBlackboard"), TEXT("The blackboard key has no key type"));
	}

	FString Alias;
	const TSharedPtr<FJsonValue> PreviousValue =
		_BehaviorTreeHandler::BlackboardValueJson(BlackboardComponent, Entry, Alias);

	if (bClear)
	{
		BlackboardComponent->ClearValue(FName(*Key));
	}
	else
	{
		FString ValueError;
		if (!_BehaviorTreeHandler::ApplyRuntimeBlackboardValue(
				BlackboardComponent, Entry, Alias, ValueField, ValueError))
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("key"), Key);
			Details->SetStringField(TEXT("type"), Alias);
			Details->SetStringField(TEXT("expected"), Alias);
			Details->SetStringField(TEXT("got"), _BehaviorTreeHandler::JsonValueKind(ValueField));
			TArray<TSharedPtr<FJsonValue>> AllowedTypes;
			AllowedTypes.Add(MakeShared<FJsonValueString>(Alias));
			Details->SetArrayField(TEXT("allowed"), AllowedTypes);
			Details->SetStringField(TEXT("message"), ValueError);
			return FUnrealMCPResult::Error(TEXT("KeyTypeMismatch"), ValueError, Details);
		}
	}

	TSharedPtr<FJsonValue> NewValue =
		_BehaviorTreeHandler::BlackboardValueJson(BlackboardComponent, Entry, Alias);
	TSharedPtr<FJsonValue> PreviousJson =
		PreviousValue.IsValid() ? PreviousValue : TSharedPtr<FJsonValue>(MakeShared<FJsonValueNull>());
	TSharedPtr<FJsonValue> NewJson =
		NewValue.IsValid() ? NewValue : TSharedPtr<FJsonValue>(MakeShared<FJsonValueNull>());

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("playing"), true);
	Payload->SetStringField(TEXT("world"), PlayWorld->GetName());
	Payload->SetObjectField(TEXT("owner"), _BehaviorTreeHandler::RuntimeOwnerJson(Actor));
	Payload->SetStringField(TEXT("component_class"), Component->GetClass()->GetPathName());
	Payload->SetStringField(
		TEXT("tree"), Component->GetCurrentTree() ? Component->GetCurrentTree()->GetPathName() : FString());
	Payload->SetBoolField(TEXT("running"), Component->IsRunning());
	Payload->SetNumberField(TEXT("world_time"), PlayWorld->GetTimeSeconds());
	Payload->SetStringField(TEXT("key"), Entry->EntryName.ToString());
	Payload->SetStringField(TEXT("type"), Alias);
	Payload->SetField(TEXT("previous_value_json"), PreviousJson);
	Payload->SetField(TEXT("value_json"), NewJson);
	Payload->SetBoolField(TEXT("cleared"), bClear);
	Payload->SetBoolField(TEXT("persisted"), false);
	Payload->SetNumberField(TEXT("scanned_actors"), ScannedActors);
	Payload->SetBoolField(TEXT("truncated"), bTruncated);
	Payload->SetBoolField(TEXT("total_exact"), !bTruncated);
	Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	Payload->SetNumberField(
		TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	return FUnrealMCPResult::Ok(Payload);
}
