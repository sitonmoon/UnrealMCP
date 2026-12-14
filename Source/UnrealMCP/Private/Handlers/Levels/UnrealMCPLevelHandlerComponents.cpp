// Component-level read/write/selection methods split out of the level handler.

#include "Handlers/Levels/UnrealMCPLevelHandler.h"
#include "Handlers/Levels/UnrealMCPLevelHandlerShared.h"

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSetComponentTransform(
	const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}
	const FUnrealMCPResult BuildResult = FUnrealMCPUtils::RejectIfBuildRunning();
	if (!BuildResult.bOk)
	{
		return BuildResult;
	}

	FString Code;
	FString Error;
	AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
		World,
		FUnrealMCPUtils::GetStringParam(Params, TEXT("name")),
		FUnrealMCPUtils::GetStringParam(Params, TEXT("level")),
		Code,
		Error);
	if (!Actor)
	{
		return FUnrealMCPUtils::ActorLookupError(World, Params, Error);
	}

	const FString ComponentName = FUnrealMCPUtils::GetStringParam(Params, TEXT("component"));
	UActorComponent* Component = ComponentName.IsEmpty()
		? Actor->GetRootComponent()
		: FUnrealMCPUtils::FindActorComponent(Actor, ComponentName, Error);
	if (!Component)
	{
		return FUnrealMCPResult::Error(
			TEXT("ComponentNotFound"),
			Error.IsEmpty() ? TEXT("Actor has no root component") : Error);
	}
	USceneComponent* SceneComponent = Cast<USceneComponent>(Component);
	if (!SceneComponent)
	{
		return FUnrealMCPResult::Error(
			TEXT("ComponentNotScene"), TEXT("The component is not a scene component"));
	}

	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	FVector Scale = FVector::OneVector;
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, Error)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, Error)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("scale"), Scale, bScale, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bLocation && !bRotation && !bScale)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("location, rotation, or scale is required"));
	}
	const bool bWorld = FUnrealMCPUtils::GetBoolParam(Params, TEXT("world"), false);

	FScopedTransaction Transaction(
		NSLOCTEXT("UnrealMCP", "SetComponentTransform", "Set Component Transform"));
	SceneComponent->Modify();
	if (bLocation)
	{
		if (bWorld)
		{
			SceneComponent->SetWorldLocation(Location);
		}
		else
		{
			SceneComponent->SetRelativeLocation(Location);
		}
	}
	if (bRotation)
	{
		if (bWorld)
		{
			SceneComponent->SetWorldRotation(Rotation);
		}
		else
		{
			SceneComponent->SetRelativeRotation(Rotation);
		}
	}
	if (bScale)
	{
		SceneComponent->SetRelativeScale3D(Scale);
	}
	SceneComponent->PostEditChange();
	_LevelHandler::RedrawEditorViewports();

	const FTransform Relative = SceneComponent->GetRelativeTransform();
	const FTransform WorldTransform = SceneComponent->GetComponentTransform();
	TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::ActorComponentToJson(Actor, SceneComponent);
	Payload->SetObjectField(
		TEXT("relative"),
		FUnrealMCPUtils::NamedTransformToJson(
			SceneComponent->GetName(),
			Relative.GetLocation(),
			Relative.Rotator(),
			Relative.GetScale3D()));
	Payload->SetObjectField(
		TEXT("world_transform"),
		FUnrealMCPUtils::NamedTransformToJson(
			SceneComponent->GetName(),
			WorldTransform.GetLocation(),
			WorldTransform.Rotator(),
			WorldTransform.GetScale3D()));
	Payload->SetBoolField(TEXT("world"), bWorld);
	FUnrealMCPUtils::AddWriteStateJson(Payload, World);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPLevelHandler::HandleSelectComponents(
	const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	const FUnrealMCPResult WorldResult = _LevelHandler::RequireWorld(World, true);
	if (!WorldResult.bOk)
	{
		return WorldResult;
	}

	const TArray<TSharedPtr<FJsonValue>>* ItemValues = nullptr;
	if (!Params.IsValid()
		|| !Params->TryGetArrayField(TEXT("components"), ItemValues)
		|| !ItemValues)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("components must be an array"));
	}
	if (ItemValues->Num() == 0 || ItemValues->Num() > _LevelHandler::GMaxSelectActors)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(
				TEXT("components must contain 1 to %d entries"),
				_LevelHandler::GMaxSelectActors));
	}

	TArray<UActorComponent*> Components;
	Components.Reserve(ItemValues->Num());
	for (int32 Index = 0; Index < ItemValues->Num(); ++Index)
	{
		const TSharedPtr<FJsonObject> Item = (*ItemValues)[Index].IsValid()
			? (*ItemValues)[Index]->AsObject()
			: nullptr;
		if (!Item.IsValid())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("components[%d] must be an object"), Index));
		}
		const FString Name = FUnrealMCPUtils::GetStringParam(Item, TEXT("name"));
		const FString LevelPath = FUnrealMCPUtils::GetStringParam(Item, TEXT("level"));
		const FString ComponentName = FUnrealMCPUtils::GetStringParam(Item, TEXT("component"));
		if (Name.IsEmpty() || ComponentName.IsEmpty())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("components[%d] needs name and component"), Index));
		}
		FString Code;
		FString Error;
		AActor* Actor = FUnrealMCPUtils::FindActorByIdentity(
			World, Name, LevelPath, Code, Error);
		if (!Actor)
		{
			return FUnrealMCPUtils::ActorLookupError(World, Item, Error);
		}
		UActorComponent* Component = FUnrealMCPUtils::FindActorComponent(
			Actor, ComponentName, Error);
		if (!Component)
		{
			return FUnrealMCPResult::Error(TEXT("ComponentNotFound"), Error);
		}
		Components.Add(Component);
	}

	const bool bReplace = FUnrealMCPUtils::GetBoolParam(Params, TEXT("replace"), true);
	if (bReplace)
	{
		GEditor->SelectNone(false, true, false);
		if (USelection* SelectedComponents = GEditor->GetSelectedComponents())
		{
			SelectedComponents->DeselectAll();
		}
	}
	for (UActorComponent* Component : Components)
	{
		GEditor->SelectComponent(Component, true, false, true);
	}
	GEditor->NoteSelectionChange();
	_LevelHandler::RedrawEditorViewports();

	TArray<TSharedPtr<FJsonValue>> Rows;
	Rows.Reserve(Components.Num());
	for (UActorComponent* Component : Components)
	{
		AActor* Actor = Component ? Component->GetOwner() : nullptr;
		TSharedPtr<FJsonObject> Row = FUnrealMCPUtils::ActorComponentToJson(Actor, Component);
		Row->SetStringField(TEXT("actor"), Actor ? Actor->GetName() : FString());
		Row->SetStringField(
			TEXT("level"),
			Actor && Actor->GetLevel() && Actor->GetLevel()->GetOutermost()
				? Actor->GetLevel()->GetOutermost()->GetName()
				: FString());
		Rows.Add(MakeShareable(new FJsonValueObject(Row)));
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("components"), Rows);
	Payload->SetNumberField(TEXT("count"), Rows.Num());
	Payload->SetBoolField(TEXT("replaced"), bReplace);
	return FUnrealMCPResult::Ok(Payload);
}
