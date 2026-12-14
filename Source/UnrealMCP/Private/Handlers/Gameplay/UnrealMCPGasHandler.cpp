#include "Handlers/Gameplay/UnrealMCPGasHandler.h"

#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Abilities/GameplayAbility.h"
#include "AttributeSet.h"
#include "GameplayAbilitySpec.h"
#include "GameplayEffect.h"
#include "GameplayEffectTypes.h"
#include "GameplayTagContainer.h"
#include "GameplayTagsManager.h"
#include "Engine/World.h"
#include "UObject/UObjectIterator.h"
#include "Utils/UnrealMCPUtils.h"

namespace _GasHandler
{
	bool Include(const FUnrealMCPJsonFieldSet* Fields, const TCHAR* Name)
	{
		return !Fields || Fields->Matches(Name);
	}

	// Both handle structs keep the integer private; ToString() is the supported accessor.
	int32 AbilityHandleValue(const FGameplayAbilitySpecHandle& Handle)
	{
		return FCString::Atoi(*Handle.ToString());
	}

	int32 EffectHandleValue(const FActiveGameplayEffectHandle& Handle)
	{
		return FCString::Atoi(*Handle.ToString());
	}

	const TArray<FString>& ComponentFields()
	{
		static const TArray<FString> Fields = {
			TEXT("name"),
			TEXT("class"),
			TEXT("path"),
			TEXT("owner"),
			TEXT("owner_label"),
			TEXT("owner_class"),
			TEXT("owner_path"),
			TEXT("via"),
			TEXT("attribute_sets"),
			TEXT("abilities"),
			TEXT("active_abilities"),
			TEXT("effects"),
			TEXT("tags")};
		return Fields;
	}

	const TArray<FString>& AbilityFields()
	{
		static const TArray<FString> Fields = {
			TEXT("index"),
			TEXT("handle"),
			TEXT("ability"),
			TEXT("ability_name"),
			TEXT("level"),
			TEXT("input_id"),
			TEXT("source_object"),
			TEXT("active_count"),
			TEXT("is_active"),
			TEXT("instancing"),
			TEXT("net_execution"),
			TEXT("dynamic_tags"),
			TEXT("cooldown_remaining"),
			TEXT("cooldown_duration"),
			TEXT("can_activate"),
			TEXT("activation_failure_tags")};
		return Fields;
	}

	const TArray<FString>& EffectFields()
	{
		static const TArray<FString> Fields = {
			TEXT("index"),
			TEXT("handle"),
			TEXT("effect"),
			TEXT("effect_path"),
			TEXT("stack_count"),
			TEXT("level"),
			TEXT("duration"),
			TEXT("period"),
			TEXT("remaining"),
			TEXT("start_time"),
			TEXT("end_time"),
			TEXT("inhibited"),
			TEXT("granted_tags"),
			TEXT("modifiers")};
		return Fields;
	}

	const TArray<FString>& AttributeFields()
	{
		static const TArray<FString> Fields = {
			TEXT("set"),
			TEXT("set_class"),
			TEXT("attribute"),
			TEXT("base"),
			TEXT("current"),
			TEXT("delta"),
			TEXT("modified")};
		return Fields;
	}

	const TArray<FString>& TagFields()
	{
		static const TArray<FString> Fields = {TEXT("tag"), TEXT("count")};
		return Fields;
	}

	bool ParseFields(
		const TSharedPtr<FJsonObject>& Params,
		const TArray<FString>& Allowed,
		FUnrealMCPJsonFieldSet& OutFields,
		FUnrealMCPResult& OutError)
	{
		FString FieldsError;
		if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), Allowed, OutFields, FieldsError))
		{
			OutError = FUnrealMCPResult::Error(TEXT("UnknownParameter"), FieldsError);
			return false;
		}
		return true;
	}

	void SetWorldFields(const TSharedPtr<FJsonObject>& Payload, bool bPie, int32 PieInstance)
	{
		if (!Payload.IsValid())
		{
			return;
		}
		Payload->SetStringField(TEXT("world"), bPie ? TEXT("pie") : TEXT("editor"));
		if (bPie && PieInstance != INDEX_NONE)
		{
			Payload->SetNumberField(TEXT("pie_instance"), PieInstance);
		}
	}

	// Resolves world + play-mode guard. bWrite rejects editor-world writes while Play/Simulate runs.
	bool RequireWorld(
		const TSharedPtr<FJsonObject>& Params,
		bool bWrite,
		UWorld*& OutWorld,
		int32& OutPieInstance,
		bool& bOutPie,
		FUnrealMCPResult& OutError)
	{
		OutWorld = nullptr;
		OutPieInstance = INDEX_NONE;
		bOutPie = FUnrealMCPUtils::GetStringParam(Params, TEXT("world"), TEXT("editor")).ToLower() == TEXT("pie");
		const FUnrealMCPResult WorldResult = FUnrealMCPUtils::ResolveWorld(Params, OutWorld, OutPieInstance);
		if (!WorldResult.bOk)
		{
			OutError = WorldResult;
			return false;
		}
		if (bOutPie)
		{
			if (!FUnrealMCPUtils::GetStringParam(Params, TEXT("level")).IsEmpty())
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("level"));
				OutError = FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("level is not accepted with world=pie"), Details);
				return false;
			}
		}
		else if (bWrite && FUnrealMCPUtils::IsPlayActive())
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("EditorInPlay"),
				TEXT("Writing to the editor world is not allowed while a play session is active; pass world=pie"));
			return false;
		}
		return true;
	}

	TArray<TSharedPtr<FJsonValue>> TagArray(const FGameplayTagContainer& Container)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Container.Num());
		for (const FGameplayTag& Tag : Container)
		{
			Values.Add(MakeShared<FJsonValueString>(Tag.ToString()));
		}
		return Values;
	}

	TSharedPtr<FJsonObject> ComponentIdentity(
		UAbilitySystemComponent* Component, const FString& Via, const FUnrealMCPJsonFieldSet* Fields = nullptr)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Component)
		{
			return Json;
		}
		AActor* Owner = Component->GetOwnerActor();
		if (Include(Fields, TEXT("name")))
		{
			Json->SetStringField(TEXT("name"), Component->GetName());
		}
		if (Include(Fields, TEXT("class")))
		{
			Json->SetStringField(
				TEXT("class"),
				Component->GetClass() ? Component->GetClass()->GetPathName() : FString());
		}
		if (Include(Fields, TEXT("path")))
		{
			Json->SetStringField(TEXT("path"), Component->GetPathName());
		}
		if (Include(Fields, TEXT("owner")))
		{
			Json->SetStringField(TEXT("owner"), Owner ? Owner->GetName() : FString());
		}
		if (Include(Fields, TEXT("owner_label")))
		{
			Json->SetStringField(TEXT("owner_label"), Owner ? Owner->GetActorLabel() : FString());
		}
		if (Include(Fields, TEXT("owner_class")))
		{
			Json->SetStringField(
				TEXT("owner_class"),
				Owner && Owner->GetClass() ? Owner->GetClass()->GetPathName() : FString());
		}
		if (Include(Fields, TEXT("owner_path")))
		{
			Json->SetStringField(TEXT("owner_path"), Owner ? Owner->GetPathName() : FString());
		}
		// Scan rows pass an empty Via: there was no resolution step to report.
		if (Include(Fields, TEXT("via")) && !Via.IsEmpty())
		{
			Json->SetStringField(TEXT("via"), Via);
		}
		return Json;
	}

	TArray<FString> AttributeSetClassNames(UAbilitySystemComponent* Component)
	{
		TArray<FString> Names;
		if (!Component)
		{
			return Names;
		}
		for (UAttributeSet* Set : Component->GetSpawnedAttributes())
		{
			if (Set && Set->GetClass())
			{
				Names.AddUnique(Set->GetClass()->GetPathName());
			}
		}
		return Names;
	}

	int32 CountOwnedTags(UAbilitySystemComponent* Component)
	{
		if (!Component)
		{
			return 0;
		}
		FGameplayTagContainer Owned;
		Component->GetOwnedGameplayTags(Owned);
		return Owned.Num();
	}

	int32 CountActiveAbilities(UAbilitySystemComponent* Component)
	{
		int32 Count = 0;
		if (!Component)
		{
			return Count;
		}
		for (const FGameplayAbilitySpec& Spec : Component->GetActivatableAbilities())
		{
			if (Spec.IsActive())
			{
				++Count;
			}
		}
		return Count;
	}

	TSharedPtr<FJsonObject> ComponentRow(
		UAbilitySystemComponent* Component, const FString& Via, const FUnrealMCPJsonFieldSet* Fields)
	{
		TSharedPtr<FJsonObject> Row = ComponentIdentity(Component, Via, Fields);
		if (!Component)
		{
			return Row;
		}
		if (Include(Fields, TEXT("attribute_sets")))
		{
			TArray<TSharedPtr<FJsonValue>> Sets;
			for (const FString& Name : AttributeSetClassNames(Component))
			{
				Sets.Add(MakeShared<FJsonValueString>(Name));
			}
			Row->SetArrayField(TEXT("attribute_sets"), Sets);
		}
		if (Include(Fields, TEXT("abilities")))
		{
			Row->SetNumberField(TEXT("abilities"), Component->GetActivatableAbilities().Num());
		}
		if (Include(Fields, TEXT("active_abilities")))
		{
			Row->SetNumberField(TEXT("active_abilities"), CountActiveAbilities(Component));
		}
		if (Include(Fields, TEXT("effects")))
		{
			Row->SetNumberField(TEXT("effects"), Component->GetNumActiveGameplayEffects());
		}
		if (Include(Fields, TEXT("tags")))
		{
			Row->SetNumberField(TEXT("tags"), CountOwnedTags(Component));
		}
		return Row;
	}

	void ScanComponents(
		UWorld* World,
		int32 MaxObjects,
		double MaxSeconds,
		TArray<UAbilitySystemComponent*>& OutComponents,
		int32& OutScanned,
		FString& OutStoppedReason)
	{
		OutComponents.Reset();
		OutScanned = 0;
		OutStoppedReason.Reset();
		const double StartSeconds = FPlatformTime::Seconds();
		for (TObjectIterator<UAbilitySystemComponent> It; It; ++It)
		{
			UAbilitySystemComponent* Component = *It;
			if (!Component || !IsValid(Component)
				|| Component->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
			{
				continue;
			}
			++OutScanned;
			if (Component->GetWorld() == World)
			{
				OutComponents.Add(Component);
				if (OutComponents.Num() >= MaxObjects)
				{
					OutStoppedReason = TEXT("objects");
					break;
				}
			}
			// Check on the first match so a zero time budget can stop a tiny fixture, then every 256.
			if (OutScanned == 1 || (OutScanned & 255) == 0)
			{
				if (FUnrealMCPUtils::ConsumeCancelRequest())
				{
					OutStoppedReason = TEXT("cancelled");
					break;
				}
				if (FPlatformTime::Seconds() - StartSeconds > MaxSeconds)
				{
					OutStoppedReason = TEXT("time");
					break;
				}
			}
		}
		OutComponents.Sort([](const UAbilitySystemComponent& Left, const UAbilitySystemComponent& Right)
		{
			return Left.GetPathName() < Right.GetPathName();
		});
	}

	// Accepts a resolved object that is an ASC, or one exposing IAbilitySystemInterface.
	UAbilitySystemComponent* AcceptComponent(UObject* Object, FString& OutVia, const TCHAR* Via)
	{
		if (!Object)
		{
			return nullptr;
		}
		if (UAbilitySystemComponent* Component = Cast<UAbilitySystemComponent>(Object))
		{
			OutVia = Via;
			return Component;
		}
		if (IAbilitySystemInterface* Interface = Cast<IAbilitySystemInterface>(Object))
		{
			if (UAbilitySystemComponent* Component = Interface->GetAbilitySystemComponent())
			{
				OutVia = Via;
				return Component;
			}
		}
		return nullptr;
	}

	UAbilitySystemComponent* ResolveComponent(
		UWorld* World,
		const TSharedPtr<FJsonObject>& Params,
		FString& OutVia,
		FUnrealMCPResult& OutError)
	{
		OutVia.Reset();
		const FString Target = FUnrealMCPUtils::GetStringParam(Params, TEXT("target"));
		const FString LevelPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("level"));
		FString Code;
		FString Message;
		UObject* Root = FUnrealMCPUtils::ResolveTargetObject(World, Target, LevelPath, Code, Message);
		if (!Root)
		{
			if (Code == TEXT("ActorNotFound"))
			{
				OutError = FUnrealMCPUtils::ActorNotFoundError(World, Target, LevelPath, Message);
			}
			else
			{
				OutError = FUnrealMCPResult::Error(Code, Message);
			}
			return nullptr;
		}

		const FString PropertyPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("property_path"));
		if (!PropertyPath.IsEmpty())
		{
			TArray<FString> Segments;
			PropertyPath.ParseIntoArray(Segments, TEXT("."), true);
			TArray<FUnrealMCPUtils::FObjectPathSegment> Resolved;
			TSharedPtr<FJsonObject> Details;
		int32 MaxDepth = 4;
		FUnrealMCPResult DepthError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("max_depth"), 4, 1, 64, MaxDepth, DepthError))
		{
			OutError = DepthError;
			return nullptr;
		}
			if (!FUnrealMCPUtils::ResolveObjectPropertyPath(
					Root,
					Segments,
					MaxDepth,
					Resolved,
					Code,
					Message,
					&Details))
			{
				OutError = FUnrealMCPResult::Error(Code, Message, Details);
				return nullptr;
			}
			UObject* Final = Resolved.Num() > 0 ? Resolved.Last().Object : Root;
			if (UAbilitySystemComponent* Component = AcceptComponent(Final, OutVia, TEXT("property_path")))
			{
				return Component;
			}
			TSharedPtr<FJsonObject> DetailsOut = MakeShared<FJsonObject>();
			DetailsOut->SetStringField(TEXT("parameter"), TEXT("property_path"));
			DetailsOut->SetStringField(TEXT("requested"), PropertyPath);
			if (Final && Final->GetClass())
			{
				DetailsOut->SetStringField(TEXT("class"), Final->GetClass()->GetPathName());
			}
			if (Final)
			{
				DetailsOut->SetStringField(TEXT("path"), Final->GetPathName());
			}
			OutError = FUnrealMCPResult::Error(
				TEXT("NotAbilitySystemComponent"),
				FString::Printf(
					TEXT("'%s' resolved to %s, which is not an AbilitySystemComponent"),
					*PropertyPath,
					Final && Final->GetClass() ? *Final->GetClass()->GetName() : TEXT("<null>")),
				DetailsOut);
			return nullptr;
		}

		if (UAbilitySystemComponent* Component = AcceptComponent(Root, OutVia, TEXT("object")))
		{
			return Component;
		}
		if (AActor* Actor = Cast<AActor>(Root))
		{
			if (UAbilitySystemComponent* Component = Actor->FindComponentByClass<UAbilitySystemComponent>())
			{
				OutVia = TEXT("component");
				return Component;
			}
			TArray<FString> Candidates;
			TArray<UActorComponent*> Components;
			Actor->GetComponents(Components);
			for (UActorComponent* Component : Components)
			{
				if (Component)
				{
					Candidates.Add(Component->GetName());
				}
			}
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("kind"), TEXT("ability_system"));
			Details->SetStringField(TEXT("requested"), Target);
			const TArray<FString> Suggested =
				FUnrealMCPUtils::SuggestNameMatches(Candidates, TEXT("AbilitySystem"), 5);
			TArray<TSharedPtr<FJsonValue>> Values;
			for (const FString& Candidate : Suggested)
			{
				Values.Add(MakeShared<FJsonValueString>(Candidate));
			}
			Details->SetArrayField(TEXT("candidates"), Values);
			Details->SetStringField(
				TEXT("hint"), TEXT("pass property_path to reach the component, for example AbilitySystemComponent"));
			OutError = FUnrealMCPResult::Error(
				TEXT("AbilitySystemNotFound"),
				FString::Printf(
					TEXT("Actor '%s' has no AbilitySystemComponent and does not implement IAbilitySystemInterface"),
					*Actor->GetName()),
				Details);
			return nullptr;
		}

		OutError = FUnrealMCPResult::Error(
			TEXT("NotAbilitySystemComponent"),
			FString::Printf(
				TEXT("'%s' is not an AbilitySystemComponent"), *Target));
		return nullptr;
	}

	const TCHAR* InstancingName(const UGameplayAbility* Ability)
	{
		if (!Ability)
		{
			return TEXT("unknown");
		}
		switch (Ability->GetInstancingPolicy())
		{
		case EGameplayAbilityInstancingPolicy::NonInstanced:
			return TEXT("non_instanced");
		case EGameplayAbilityInstancingPolicy::InstancedPerActor:
			return TEXT("instanced_per_actor");
		case EGameplayAbilityInstancingPolicy::InstancedPerExecution:
			return TEXT("instanced_per_execution");
		default:
			return TEXT("unknown");
		}
	}

	const TCHAR* NetExecutionName(const UGameplayAbility* Ability)
	{
		if (!Ability)
		{
			return TEXT("unknown");
		}
		switch (Ability->GetNetExecutionPolicy())
		{
		case EGameplayAbilityNetExecutionPolicy::LocalOnly:
			return TEXT("local_only");
		case EGameplayAbilityNetExecutionPolicy::LocalPredicted:
			return TEXT("local_predicted");
		case EGameplayAbilityNetExecutionPolicy::ServerOnly:
			return TEXT("server_only");
		case EGameplayAbilityNetExecutionPolicy::ServerInitiated:
			return TEXT("server_initiated");
		default:
			return TEXT("unknown");
		}
	}

	bool HasActorInfo(UAbilitySystemComponent* Component)
	{
		return Component && Component->AbilityActorInfo.IsValid()
			&& Component->AbilityActorInfo->OwnerActor.IsValid()
			&& Component->AbilityActorInfo->AvatarActor.IsValid();
	}

	TSharedPtr<FJsonObject> AbilityRow(
		UAbilitySystemComponent* Component,
		const FGameplayAbilitySpec& Spec,
		int32 Index,
		bool bIncludeActivation,
		const FUnrealMCPJsonFieldSet* Fields)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		const UGameplayAbility* Ability = Spec.Ability;
		if (Include(Fields, TEXT("index")))
		{
			Row->SetNumberField(TEXT("index"), Index);
		}
		if (Include(Fields, TEXT("handle")))
		{
			Row->SetNumberField(TEXT("handle"), AbilityHandleValue(Spec.Handle));
		}
		if (Include(Fields, TEXT("ability")))
		{
			Row->SetStringField(
				TEXT("ability"), Ability && Ability->GetClass() ? Ability->GetClass()->GetPathName() : FString());
		}
		if (Include(Fields, TEXT("ability_name")))
		{
			Row->SetStringField(
				TEXT("ability_name"), Ability && Ability->GetClass() ? Ability->GetClass()->GetName() : FString());
		}
		if (Include(Fields, TEXT("level")))
		{
			Row->SetNumberField(TEXT("level"), Spec.Level);
		}
		if (Include(Fields, TEXT("input_id")))
		{
			Row->SetNumberField(TEXT("input_id"), Spec.InputID);
		}
		if (Include(Fields, TEXT("source_object")))
		{
			Row->SetStringField(
				TEXT("source_object"), Spec.SourceObject ? Spec.SourceObject->GetPathName() : FString());
		}
		if (Include(Fields, TEXT("active_count")))
		{
			Row->SetNumberField(TEXT("active_count"), static_cast<int32>(Spec.ActiveCount));
		}
		if (Include(Fields, TEXT("is_active")))
		{
			Row->SetBoolField(TEXT("is_active"), Spec.IsActive());
		}
		if (Include(Fields, TEXT("instancing")))
		{
			Row->SetStringField(TEXT("instancing"), InstancingName(Ability));
		}
		if (Include(Fields, TEXT("net_execution")))
		{
			Row->SetStringField(TEXT("net_execution"), NetExecutionName(Ability));
		}
		if (Include(Fields, TEXT("dynamic_tags")))
		{
			Row->SetArrayField(TEXT("dynamic_tags"), TagArray(Spec.DynamicAbilityTags));
		}

		const FGameplayAbilityActorInfo* ActorInfo =
			Component && Component->AbilityActorInfo.IsValid() ? Component->AbilityActorInfo.Get() : nullptr;
		const bool bActorInfoReady = HasActorInfo(Component);
		bool bHasCooldown = false;
		float Remaining = 0.f;
		float Duration = 0.f;
		if (bActorInfoReady && Ability)
		{
			Ability->GetCooldownTimeRemainingAndDuration(Spec.Handle, ActorInfo, Remaining, Duration);
			bHasCooldown = true;
		}
		if (Include(Fields, TEXT("cooldown_remaining")))
		{
			if (bHasCooldown)
			{
				Row->SetNumberField(TEXT("cooldown_remaining"), Remaining);
			}
			else
			{
				Row->SetField(TEXT("cooldown_remaining"), MakeShared<FJsonValueNull>());
			}
		}
		if (Include(Fields, TEXT("cooldown_duration")))
		{
			if (bHasCooldown)
			{
				Row->SetNumberField(TEXT("cooldown_duration"), Duration);
			}
			else
			{
				Row->SetField(TEXT("cooldown_duration"), MakeShared<FJsonValueNull>());
			}
		}

		if (bIncludeActivation && Include(Fields, TEXT("can_activate")))
		{
			bool bCanActivate = false;
			FGameplayTagContainer RelevantTags;
			if (bActorInfoReady && Ability)
			{
				bCanActivate = Ability->CanActivateAbility(
					Spec.Handle, ActorInfo, nullptr, nullptr, &RelevantTags);
			}
			Row->SetBoolField(TEXT("can_activate"), bCanActivate);
			if (Include(Fields, TEXT("activation_failure_tags")))
			{
				Row->SetArrayField(TEXT("activation_failure_tags"), TagArray(RelevantTags));
			}
		}
		return Row;
	}

	bool ValidateHandleSelector(
		const TSharedPtr<FJsonObject>& Params, FUnrealMCPResult& OutError)
	{
		const bool bHasHandle = Params.IsValid() && Params->HasField(TEXT("handle"));
		const bool bHasIndex = Params.IsValid() && Params->HasField(TEXT("index"));
		if (bHasHandle == bHasIndex)
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("pass exactly one of handle or index"));
			return false;
		}
		return true;
	}

	FGameplayAbilitySpec* FindAbilitySpecByHandle(
		UAbilitySystemComponent* Component, int32 Handle)
	{
		if (!Component)
		{
			return nullptr;
		}
		for (FGameplayAbilitySpec& Spec : Component->GetActivatableAbilities())
		{
			if (AbilityHandleValue(Spec.Handle) == Handle)
			{
				return &Spec;
			}
		}
		return nullptr;
	}

	// Accepts exactly one of "handle" or "index".
	bool ResolveAbilitySpec(
		UAbilitySystemComponent* Component,
		const TSharedPtr<FJsonObject>& Params,
		FGameplayAbilitySpec*& OutSpec,
		int32& OutIndex,
		FUnrealMCPResult& OutError)
	{
		OutSpec = nullptr;
		OutIndex = INDEX_NONE;
		const bool bHasHandle = Params.IsValid() && Params->HasField(TEXT("handle"));
		const bool bHasIndex = Params.IsValid() && Params->HasField(TEXT("index"));
		if (bHasHandle == bHasIndex)
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("pass exactly one of handle or index"));
			return false;
		}
		TArray<FGameplayAbilitySpec>& Specs = Component->GetActivatableAbilities();
		if (bHasIndex)
		{
			FUnrealMCPResult IndexError;
			if (!FUnrealMCPUtils::ReadIntRange(
					Params, TEXT("index"), INDEX_NONE, -1, MAX_int32, OutIndex, IndexError))
			{
				OutError = IndexError;
				return false;
			}
			const int32 Index = OutIndex;
			if (Index < 0 || Index >= Specs.Num())
			{
				TArray<FString> Candidates;
				for (int32 i = 0; i < Specs.Num(); ++i)
				{
					Candidates.Add(FString::Printf(TEXT("index=%d handle=%d"), i, AbilityHandleValue(Specs[i].Handle)));
				}
				OutError = FUnrealMCPUtils::NotFoundError(
					TEXT("AbilityNotFound"),
					TEXT("ability"),
					FString::FromInt(Index),
					FString::Printf(TEXT("No granted ability at index %d"), Index),
					Candidates);
				return false;
			}
			OutSpec = &Specs[Index];
			OutIndex = Index;
			return true;
		}

		const int32 Handle = FUnrealMCPUtils::GetIntParam(Params, TEXT("handle"), INDEX_NONE);
		for (int32 i = 0; i < Specs.Num(); ++i)
		{
			if (AbilityHandleValue(Specs[i].Handle) == Handle)
			{
				OutSpec = &Specs[i];
				OutIndex = i;
				return true;
			}
		}
		TArray<FString> Candidates;
		for (int32 i = 0; i < Specs.Num(); ++i)
		{
			Candidates.Add(FString::Printf(TEXT("handle=%d index=%d"), AbilityHandleValue(Specs[i].Handle), i));
		}
		OutError = FUnrealMCPUtils::NotFoundError(
			TEXT("AbilityNotFound"),
			TEXT("ability"),
			FString::FromInt(Handle),
			FString::Printf(TEXT("No granted ability with handle %d"), Handle),
			Candidates);
		return false;
	}

	bool IsAttributeProperty(const FProperty* Property)
	{
		if (!Property || Property->HasAnyPropertyFlags(CPF_Transient))
		{
			return false;
		}
		if (FGameplayAttribute::IsGameplayAttributeDataProperty(Property))
		{
			return true;
		}
		// Plain float attribute sets (for example UAbilitySystemTestAttributeSet) are numeric properties.
		const FNumericProperty* Numeric = CastField<FNumericProperty>(Property);
		return Numeric && Numeric->IsFloatingPoint();
	}

	struct AttributeMatch
	{
		FGameplayAttribute Attribute;
		UAttributeSet* Set = nullptr;
	};

	bool ResolveAttribute(
		UAbilitySystemComponent* Component,
		const FString& AttributeName,
		const FString& SetFilter,
		FGameplayAttribute& OutAttribute,
		UAttributeSet*& OutSet,
		FUnrealMCPResult& OutError)
	{
		OutAttribute = FGameplayAttribute();
		OutSet = nullptr;
		TArray<FString> Candidates;
		TArray<AttributeMatch> Matches;
		for (UAttributeSet* Set : Component->GetSpawnedAttributes())
		{
			if (!Set || !Set->GetClass())
			{
				continue;
			}
			const FString SetName = Set->GetClass()->GetName();
			if (!SetFilter.IsEmpty() && !FUnrealMCPUtils::MatchesNameFilter(SetName, SetFilter))
			{
				continue;
			}
			for (TFieldIterator<FProperty> It(Set->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				FProperty* Property = *It;
				if (!IsAttributeProperty(Property))
				{
					continue;
				}
				const FString Name = Property->GetName();
				const FString Qualified = SetName + TEXT(".") + Name;
				Candidates.AddUnique(Qualified);
				if (Name.Equals(AttributeName, ESearchCase::IgnoreCase)
					|| Qualified.Equals(AttributeName, ESearchCase::IgnoreCase))
				{
					AttributeMatch Match;
					Match.Attribute = FGameplayAttribute(Property);
					Match.Set = Set;
					Matches.Add(Match);
				}
			}
		}
		if (Matches.Num() == 0)
		{
			OutError = FUnrealMCPUtils::NotFoundError(
				TEXT("AttributeNotFound"),
				TEXT("attribute"),
				AttributeName,
				FString::Printf(TEXT("Attribute '%s' was not found on this component"), *AttributeName),
				Candidates);
			return false;
		}
		if (Matches.Num() > 1)
		{
			TArray<FString> Qualified;
			for (const AttributeMatch& Match : Matches)
			{
				Qualified.Add(FString::Printf(
					TEXT("%s.%s"),
					Match.Set && Match.Set->GetClass() ? *Match.Set->GetClass()->GetName() : TEXT("<null>"),
					*Match.Attribute.GetName()));
			}
			OutError = FUnrealMCPUtils::NotFoundError(
				TEXT("AttributeAmbiguous"),
				TEXT("attribute"),
				AttributeName,
				FString::Printf(
					TEXT("Attribute '%s' exists on %d attribute sets; pass attribute_set"),
					*AttributeName,
					Matches.Num()),
				Qualified);
			return false;
		}
		OutAttribute = Matches[0].Attribute;
		OutSet = Matches[0].Set;
		return true;
	}

	TSharedPtr<FJsonObject> AttributeRow(
		UAbilitySystemComponent* Component,
		UAttributeSet* Set,
		const FGameplayAttribute& Attribute,
		const FUnrealMCPJsonFieldSet* Fields)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		const float Base = Component->GetNumericAttributeBase(Attribute);
		const float Current = Component->GetNumericAttribute(Attribute);
		if (Include(Fields, TEXT("set")))
		{
			Row->SetStringField(TEXT("set"), Set && Set->GetClass() ? Set->GetClass()->GetName() : FString());
		}
		if (Include(Fields, TEXT("set_class")))
		{
			Row->SetStringField(
				TEXT("set_class"), Set && Set->GetClass() ? Set->GetClass()->GetPathName() : FString());
		}
		if (Include(Fields, TEXT("attribute")))
		{
			Row->SetStringField(TEXT("attribute"), Attribute.GetName());
		}
		if (Include(Fields, TEXT("base")))
		{
			Row->SetNumberField(TEXT("base"), Base);
		}
		if (Include(Fields, TEXT("current")))
		{
			Row->SetNumberField(TEXT("current"), Current);
		}
		if (Include(Fields, TEXT("delta")))
		{
			Row->SetNumberField(TEXT("delta"), Current - Base);
		}
		if (Include(Fields, TEXT("modified")))
		{
			Row->SetBoolField(TEXT("modified"), !FMath::IsNearlyEqual(Base, Current, 1.e-4f));
		}
		return Row;
	}

	bool ResolveTag(const FString& TagName, FGameplayTag& OutTag, FUnrealMCPResult& OutError)
	{
		OutTag = FGameplayTag();
		if (TagName.IsEmpty())
		{
			OutError = FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tag name is empty"));
			return false;
		}
		const FGameplayTag Tag =
			UGameplayTagsManager::Get().RequestGameplayTag(FName(*TagName), /*ErrorIfNotFound=*/false);
		if (Tag.IsValid())
		{
			OutTag = Tag;
			return true;
		}
		FGameplayTagContainer AllTags;
		UGameplayTagsManager::Get().RequestAllGameplayTags(AllTags, /*OnlyIncludeDictionaryTags=*/false);
		TArray<FString> Candidates;
		Candidates.Reserve(AllTags.Num());
		for (const FGameplayTag& Known : AllTags)
		{
			Candidates.Add(Known.ToString());
		}
		OutError = FUnrealMCPUtils::NotFoundError(
			TEXT("TagNotFound"),
			TEXT("tag"),
			TagName,
			FString::Printf(TEXT("Gameplay tag '%s' is not registered"), *TagName),
			Candidates);
		return false;
	}

	TSharedPtr<FJsonObject> TagRow(const FGameplayTag& Tag, int32 Count, const FUnrealMCPJsonFieldSet* Fields)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		if (Include(Fields, TEXT("tag")))
		{
			Row->SetStringField(TEXT("tag"), Tag.ToString());
		}
		if (Include(Fields, TEXT("count")))
		{
			Row->SetNumberField(TEXT("count"), Count);
		}
		return Row;
	}

	TSharedPtr<FJsonObject> ActorInfo(UAbilitySystemComponent* Component)
	{
		TSharedPtr<FJsonObject> Info = MakeShared<FJsonObject>();
		AActor* OwnerActor =
			Component && Component->AbilityActorInfo.IsValid() ? Component->AbilityActorInfo->OwnerActor.Get() : nullptr;
		AActor* AvatarActor =
			Component && Component->AbilityActorInfo.IsValid() ? Component->AbilityActorInfo->AvatarActor.Get() : nullptr;
		Info->SetStringField(TEXT("owner_actor"), OwnerActor ? OwnerActor->GetName() : FString());
		Info->SetStringField(TEXT("avatar_actor"), AvatarActor ? AvatarActor->GetName() : FString());
		Info->SetBoolField(
			TEXT("is_authoritative"), Component ? Component->IsOwnerActorAuthoritative() : false);
		return Info;
	}

	// Rejects the write paths guarded by check() inside the engine.
	bool RequireAuthority(UAbilitySystemComponent* Component, FUnrealMCPResult& OutError)
	{
		if (Component->IsOwnerActorAuthoritative())
		{
			return true;
		}
		OutError = FUnrealMCPResult::Error(
			TEXT("NotAuthoritative"),
			TEXT("This component is a simulated proxy; the engine asserts on ability changes outside authority"));
		return false;
	}

	const TCHAR* ModOpName(TEnumAsByte<EGameplayModOp::Type> Op)
	{
		switch (Op)
		{
		case EGameplayModOp::Additive:
			return TEXT("additive");
		case EGameplayModOp::Multiplicitive:
			return TEXT("multiplicative");
		case EGameplayModOp::Division:
			return TEXT("division");
		case EGameplayModOp::Override:
			return TEXT("override");
		default:
			return TEXT("unknown");
		}
	}

	TSharedPtr<FJsonObject> EffectRow(
		const FActiveGameplayEffect& Effect,
		int32 Index,
		float WorldTime,
		bool bIncludeModifiers,
		const FUnrealMCPJsonFieldSet* Fields)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		const FGameplayEffectSpec& Spec = Effect.Spec;
		if (Include(Fields, TEXT("index")))
		{
			Row->SetNumberField(TEXT("index"), Index);
		}
		if (Include(Fields, TEXT("handle")))
		{
			Row->SetNumberField(TEXT("handle"), EffectHandleValue(Effect.Handle));
		}
		if (Include(Fields, TEXT("effect")))
		{
			Row->SetStringField(
				TEXT("effect"),
				Spec.Def && Spec.Def->GetClass() ? Spec.Def->GetClass()->GetPathName() : FString());
		}
		if (Include(Fields, TEXT("effect_path")))
		{
			Row->SetStringField(TEXT("effect_path"), Spec.Def ? Spec.Def->GetPathName() : FString());
		}
		if (Include(Fields, TEXT("stack_count")))
		{
			Row->SetNumberField(TEXT("stack_count"), Spec.StackCount);
		}
		if (Include(Fields, TEXT("level")))
		{
			Row->SetNumberField(TEXT("level"), Spec.GetLevel());
		}
		if (Include(Fields, TEXT("duration")))
		{
			Row->SetNumberField(TEXT("duration"), Effect.GetDuration());
		}
		if (Include(Fields, TEXT("period")))
		{
			Row->SetNumberField(TEXT("period"), Effect.GetPeriod());
		}
		if (Include(Fields, TEXT("remaining")))
		{
			Row->SetNumberField(TEXT("remaining"), Effect.GetTimeRemaining(WorldTime));
		}
		if (Include(Fields, TEXT("start_time")))
		{
			Row->SetNumberField(TEXT("start_time"), Effect.StartWorldTime);
		}
		if (Include(Fields, TEXT("end_time")))
		{
			Row->SetNumberField(TEXT("end_time"), Effect.GetEndTime());
		}
		if (Include(Fields, TEXT("inhibited")))
		{
			Row->SetBoolField(TEXT("inhibited"), Effect.bIsInhibited);
		}
		if (Include(Fields, TEXT("granted_tags")))
		{
			Row->SetArrayField(TEXT("granted_tags"), TagArray(Spec.DynamicGrantedTags));
		}
		if (bIncludeModifiers && Include(Fields, TEXT("modifiers")))
		{
			TArray<TSharedPtr<FJsonValue>> Modifiers;
			if (Spec.Def)
			{
				for (const FGameplayModifierInfo& Info : Spec.Def->Modifiers)
				{
					TSharedPtr<FJsonObject> Modifier = MakeShared<FJsonObject>();
					Modifier->SetStringField(TEXT("attribute"), Info.Attribute.GetName());
					Modifier->SetStringField(TEXT("op"), ModOpName(Info.ModifierOp));
					float Magnitude = 0.f;
					if (Info.ModifierMagnitude.GetStaticMagnitudeIfPossible(Spec.GetLevel(), Magnitude))
					{
						Modifier->SetNumberField(TEXT("magnitude"), Magnitude);
					}
					else
					{
						Modifier->SetField(TEXT("magnitude"), MakeShared<FJsonValueNull>());
					}
					Modifiers.Add(MakeShared<FJsonValueObject>(Modifier));
				}
			}
			Row->SetArrayField(TEXT("modifiers"), Modifiers);
		}
		return Row;
	}

	const FActiveGameplayEffect* FindActiveEffect(
		UAbilitySystemComponent* Component, int32 HandleValue)
	{
		FActiveGameplayEffectHandle Handle(HandleValue);
		return Component->GetActiveGameplayEffect(Handle);
	}

	bool ResolveEffectHandle(
		UAbilitySystemComponent* Component,
		int32 HandleValue,
		const FActiveGameplayEffect*& OutEffect,
		FUnrealMCPResult& OutError)
	{
		OutEffect = FindActiveEffect(Component, HandleValue);
		if (OutEffect)
		{
			return true;
		}
		TArray<FString> Candidates;
		for (const FActiveGameplayEffectHandle& Handle : Component->GetActiveEffects(FGameplayEffectQuery()))
		{
			const FActiveGameplayEffect* Active = Component->GetActiveGameplayEffect(Handle);
			Candidates.Add(FString::Printf(
				TEXT("handle=%d %s"),
				EffectHandleValue(Handle),
				Active && Active->Spec.Def && Active->Spec.Def->GetClass()
					? *Active->Spec.Def->GetClass()->GetName()
					: TEXT("<null>")));
		}
		OutError = FUnrealMCPUtils::NotFoundError(
			TEXT("EffectNotFound"),
			TEXT("effect"),
			FString::FromInt(HandleValue),
			FString::Printf(TEXT("No active gameplay effect with handle %d"), HandleValue),
			Candidates);
		return false;
	}
}

FUnrealMCPResult FUnrealMCPGasHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("list_components"))
	{
		return HandleListComponents(Params);
	}
	if (Method == TEXT("get_component"))
	{
		return HandleGetComponent(Params);
	}
	if (Method == TEXT("list_abilities"))
	{
		return HandleListAbilities(Params);
	}
	if (Method == TEXT("give_ability"))
	{
		return HandleGiveAbility(Params);
	}
	if (Method == TEXT("clear_ability"))
	{
		return HandleClearAbility(Params);
	}
	if (Method == TEXT("clear_all_abilities"))
	{
		return HandleClearAllAbilities(Params);
	}
	if (Method == TEXT("activate_ability"))
	{
		return HandleActivateAbility(Params);
	}
	if (Method == TEXT("cancel_ability"))
	{
		return HandleCancelAbility(Params);
	}
	if (Method == TEXT("list_effects"))
	{
		return HandleListEffects(Params);
	}
	if (Method == TEXT("apply_effect"))
	{
		return HandleApplyEffect(Params);
	}
	if (Method == TEXT("remove_effects"))
	{
		return HandleRemoveEffects(Params);
	}
	if (Method == TEXT("get_attributes"))
	{
		return HandleGetAttributes(Params);
	}
	if (Method == TEXT("set_attribute"))
	{
		return HandleSetAttribute(Params);
	}
	if (Method == TEXT("get_tags"))
	{
		return HandleGetTags(Params);
	}
	if (Method == TEXT("set_tags"))
	{
		return HandleSetTags(Params);
	}
	if (Method == TEXT("init_actor_info"))
	{
		return HandleInitActorInfo(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleListComponents(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, false, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	FUnrealMCPJsonFieldSet Fields;
	if (!_GasHandler::ParseFields(Params, _GasHandler::ComponentFields(), Fields, Error))
	{
		return Error;
	}

	int32 MaxObjects = 2000;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_objects"), 2000, 1, 20000, MaxObjects, ParamReadError0))
	{
		return ParamReadError0;
	}
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.0, 60.0, MaxSeconds, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double StartSeconds = FPlatformTime::Seconds();

	TArray<UAbilitySystemComponent*> Components;
	int32 Scanned = 0;
	FString StoppedReason;
	_GasHandler::ScanComponents(World, MaxObjects, MaxSeconds, Components, Scanned, StoppedReason);

	TArray<TSharedPtr<FJsonValue>> Rows;
	Rows.Reserve(Components.Num());
	for (UAbilitySystemComponent* Component : Components)
	{
		Rows.Add(MakeShared<FJsonValueObject>(
			_GasHandler::ComponentRow(Component, FString(), &Fields)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("components"), Rows);
	Payload->SetNumberField(TEXT("scanned_objects"), Scanned);
	Payload->SetNumberField(TEXT("max_objects"), MaxObjects);
	Payload->SetBoolField(TEXT("scan_truncated"), !StoppedReason.IsEmpty());
	if (!StoppedReason.IsEmpty())
	{
		Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	}
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("components"), Params);
	Payload->SetBoolField(TEXT("total_exact"), StoppedReason.IsEmpty());
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPGasHandler::HandleGetComponent(const TSharedPtr<FJsonObject>& Params) const
{
	UWorld* World = nullptr;
	int32 PieInstance = INDEX_NONE;
	bool bPie = false;
	FUnrealMCPResult Error;
	if (!_GasHandler::RequireWorld(Params, false, World, PieInstance, bPie, Error))
	{
		return Error;
	}
	FString Via;
	UAbilitySystemComponent* Component = _GasHandler::ResolveComponent(World, Params, Via, Error);
	if (!Component)
	{
		return Error;
	}

	TSharedPtr<FJsonObject> Payload = _GasHandler::ComponentRow(Component, Via, nullptr);
	Payload->SetStringField(TEXT("target"), FUnrealMCPUtils::GetStringParam(Params, TEXT("target")));
	Payload->SetStringField(
		TEXT("property_path"), FUnrealMCPUtils::GetStringParam(Params, TEXT("property_path")));
	Payload->SetBoolField(TEXT("has_actor_info"), _GasHandler::HasActorInfo(Component));
	Payload->SetObjectField(TEXT("actor_info"), _GasHandler::ActorInfo(Component));
	Payload->SetBoolField(TEXT("is_authoritative"), Component->IsOwnerActorAuthoritative());

	TArray<TSharedPtr<FJsonValue>> Sets;
	for (UAttributeSet* Set : Component->GetSpawnedAttributes())
	{
		if (!Set || !Set->GetClass())
		{
			continue;
		}
		TSharedPtr<FJsonObject> SetJson = MakeShared<FJsonObject>();
		SetJson->SetStringField(TEXT("name"), Set->GetClass()->GetName());
		SetJson->SetStringField(TEXT("class"), Set->GetClass()->GetPathName());
		int32 AttributeCount = 0;
		for (TFieldIterator<FProperty> It(Set->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (_GasHandler::IsAttributeProperty(*It))
			{
				++AttributeCount;
			}
		}
		SetJson->SetNumberField(TEXT("attribute_count"), AttributeCount);
		Sets.Add(MakeShared<FJsonValueObject>(SetJson));
	}
	Payload->SetArrayField(TEXT("attribute_sets"), Sets);
	_GasHandler::SetWorldFields(Payload, bPie, PieInstance);
	return FUnrealMCPResult::Ok(Payload);
}

namespace _GasHandler
{
	struct TagAction
	{
		FGameplayTag Tag;
		FString Text;
		FString Action;
		int32 Count = 1;
	};

	bool ReadTagCounts(
		const TSharedPtr<FJsonObject>& Params,
		TArray<TagAction>& OutActions,
		FUnrealMCPResult& OutError)
	{
		if (!Params.IsValid() || !Params->HasField(TEXT("counts")))
		{
			return true;
		}
		const TArray<TSharedPtr<FJsonValue>>* Entries = nullptr;
		if (!Params->TryGetArrayField(TEXT("counts"), Entries) || !Entries)
		{
			OutError = FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("counts must be an array of {tag, count} objects"));
			return false;
		}
		for (int32 EntryIndex = 0; EntryIndex < Entries->Num(); ++EntryIndex)
		{
			const TSharedPtr<FJsonValue>& Value = (*Entries)[EntryIndex];
			const TSharedPtr<FJsonObject> Entry = Value.IsValid() ? Value->AsObject() : nullptr;
			if (!Entry.IsValid())
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("counts"));
				Details->SetNumberField(TEXT("index"), EntryIndex);
				OutError = FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("counts entries must be objects"), Details);
				return false;
			}
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Entry->Values)
			{
				if (Pair.Key != TEXT("tag") && Pair.Key != TEXT("count"))
				{
					TArray<TSharedPtr<FJsonValue>> Allowed;
					Allowed.Add(MakeShared<FJsonValueString>(TEXT("tag")));
					Allowed.Add(MakeShared<FJsonValueString>(TEXT("count")));
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), TEXT("counts"));
					Details->SetStringField(TEXT("unknown"), Pair.Key);
					Details->SetArrayField(TEXT("allowed"), Allowed);
					OutError = FUnrealMCPResult::Error(
						TEXT("UnknownParameter"), TEXT("Unknown key in counts entry"), Details);
					return false;
				}
			}
			FString TagText;
			double CountValue = 0.0;
			if (!Entry->TryGetStringField(TEXT("tag"), TagText) || TagText.IsEmpty())
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("counts"));
				Details->SetNumberField(TEXT("index"), EntryIndex);
				Details->SetStringField(TEXT("field"), TEXT("tag"));
				OutError = FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("counts entries require a non-empty tag string"), Details);
				return false;
			}
			if (!Entry->TryGetNumberField(TEXT("count"), CountValue))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("counts"));
				Details->SetNumberField(TEXT("index"), EntryIndex);
				Details->SetStringField(TEXT("field"), TEXT("count"));
				OutError = FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("counts entries require a numeric count"), Details);
				return false;
			}
			if (CountValue < 0.0)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), TEXT("counts"));
				Details->SetNumberField(TEXT("index"), EntryIndex);
				Details->SetStringField(TEXT("field"), TEXT("count"));
				OutError = FUnrealMCPResult::Error(
					TEXT("InvalidRequest"), TEXT("counts entries must not be negative"), Details);
				return false;
			}
			TagAction Action;
			Action.Text = TagText;
			Action.Action = TEXT("set");
			Action.Count = static_cast<int32>(CountValue);
			if (!ResolveTag(Action.Text, Action.Tag, OutError))
			{
				return false;
			}
			OutActions.Add(Action);
		}
		return true;
	}
}
#include "Handlers/Gameplay/UnrealMCPGasHandlerContent.inl"
#include "Handlers/Gameplay/UnrealMCPGasHandlerRuntime.inl"
