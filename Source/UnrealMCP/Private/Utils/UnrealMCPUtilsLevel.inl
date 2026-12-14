// Split from UnrealMCPUtils.cpp. Method definitions only; helpers stay in the main translation unit.

FString FUnrealMCPUtils::NormalizeLevelPackage(const FString& LevelPath)
{
	FString Error;
	FUnrealMCPAssetPath Parsed;
	if (ParseAssetPath(LevelPath, Parsed, Error))
	{
		return Parsed.PackageName;
	}
	return LevelPath;
}

UWorld* FUnrealMCPUtils::GetEditorWorld(FString& OutError)
{
	if (!GEditor)
	{
		OutError = TEXT("Editor is not available");
		return nullptr;
	}
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World)
	{
		OutError = TEXT("No editor world is open");
		return nullptr;
	}
	return World;
}

bool FUnrealMCPUtils::IsPlayActive()
{
	return GEditor && GEditor->IsPlaySessionInProgress();
}

int32 FUnrealMCPUtils::PieInstanceOf(const UWorld* World)
{
	if (!GEngine || !World)
	{
		return INDEX_NONE;
	}
	const TIndirectArray<FWorldContext>& Contexts = GEngine->GetWorldContexts();
	for (int32 Index = 0; Index < Contexts.Num(); ++Index)
	{
		if (Contexts[Index].World() == World)
		{
			return Contexts[Index].PIEInstance;
		}
	}
	return INDEX_NONE;
}

FUnrealMCPResult FUnrealMCPUtils::ResolvePlayWorld(
	const TSharedPtr<FJsonObject>& Params, UWorld*& OutWorld, int32& OutInstance)
{
	OutWorld = nullptr;
	OutInstance = INDEX_NONE;
	if (!GEditor)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("Editor is not available"));
	}

	const bool bSpecified = Params.IsValid() && Params->HasField(TEXT("pie_instance"));
	if (!bSpecified)
	{
		OutWorld = GEditor->PlayWorld;
		if (!OutWorld)
		{
			return FUnrealMCPResult::Error(TEXT("NotPlaying"), TEXT("No play world is active"));
		}
		OutInstance = PieInstanceOf(OutWorld);
		return FUnrealMCPResult::Ok();
	}

	const int32 Requested = GetIntParam(Params, TEXT("pie_instance"));
	bool bAnyPlayWorld = GEditor->PlayWorld != nullptr;
	if (GEngine)
	{
		const TIndirectArray<FWorldContext>& Contexts = GEngine->GetWorldContexts();
		for (int32 Index = 0; Index < Contexts.Num(); ++Index)
		{
			const FWorldContext& Context = Contexts[Index];
			UWorld* World = Context.World();
			if (!World || !World->IsPlayInEditor())
			{
				continue;
			}
			bAnyPlayWorld = true;
			if (Context.PIEInstance == Requested)
			{
				OutWorld = World;
				OutInstance = Requested;
				return FUnrealMCPResult::Ok();
			}
		}
	}
	if (!bAnyPlayWorld)
	{
		return FUnrealMCPResult::Error(TEXT("NotPlaying"), TEXT("No play world is active"));
	}
	return FUnrealMCPResult::Error(
		TEXT("WorldNotFound"),
		FString::Printf(TEXT("PIE world instance %d was not found"), Requested));
}

FUnrealMCPResult FUnrealMCPUtils::ResolveWorld(
	const TSharedPtr<FJsonObject>& Params, UWorld*& OutWorld, int32& OutPieInstance)
{
	OutWorld = nullptr;
	OutPieInstance = INDEX_NONE;
	const FString WorldMode = GetStringParam(Params, TEXT("world"), TEXT("editor")).ToLower();
	if (WorldMode == TEXT("pie"))
	{
		return ResolvePlayWorld(Params, OutWorld, OutPieInstance);
	}
	if (WorldMode != TEXT("editor"))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("world"));
		Details->SetStringField(TEXT("unknown"), WorldMode);
		TArray<TSharedPtr<FJsonValue>> Allowed;
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("editor")));
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("pie")));
		Details->SetArrayField(TEXT("allowed"), Allowed);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("world must be editor or pie"), Details);
	}
	if (Params.IsValid() && Params->HasField(TEXT("pie_instance")))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("pie_instance"));
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("pie_instance is only accepted with world=pie"), Details);
	}
	FString WorldError;
	OutWorld = GetEditorWorld(WorldError);
	if (!OutWorld)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), WorldError);
	}
	return FUnrealMCPResult::Ok();
}

UObject* FUnrealMCPUtils::ResolveTargetObject(
	UWorld* World,
	const FString& Target,
	const FString& LevelPath,
	FString& OutCode,
	FString& OutError)
{
	OutCode.Reset();
	OutError.Reset();
	if (Target.IsEmpty())
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("target is required");
		return nullptr;
	}
	if (!Target.StartsWith(TEXT("/")))
	{
		return FindActorByIdentity(World, Target, LevelPath, OutCode, OutError);
	}

	UObject* Root = FindObject<UObject>(nullptr, *Target);
	if (!Root)
	{
		OutCode = TEXT("ObjectNotFound");
		OutError = FString::Printf(TEXT("No object at '%s'"), *Target);
		return nullptr;
	}
	UWorld* ObjectWorld = nullptr;
	for (UObject* Outer = Root->GetOuter(); Outer; Outer = Outer->GetOuter())
	{
		if (UWorld* Candidate = Cast<UWorld>(Outer))
		{
			ObjectWorld = Candidate;
			break;
		}
	}
	if (ObjectWorld && ObjectWorld != World)
	{
		OutCode = TEXT("ObjectNotFound");
		OutError = FString::Printf(
			TEXT("'%s' does not belong to the requested world"), *Target);
		return nullptr;
	}
	return Root;
}

ULevel* FUnrealMCPUtils::FindLoadedLevel(UWorld* World, const FString& LevelPath, bool& bOutSpecified, FString& OutError)
{
	bOutSpecified = !LevelPath.IsEmpty();
	if (!bOutSpecified)
	{
		return nullptr;
	}
	const FString PackageName = NormalizeLevelPackage(LevelPath);
	for (ULevel* Level : World->GetLevels())
	{
		if (Level && Level->GetOutermost() && Level->GetOutermost()->GetName().Equals(PackageName, ESearchCase::IgnoreCase))
		{
			return Level;
		}
	}
	if (LevelPath.Contains(TEXT("UEDPIE_"), ESearchCase::IgnoreCase))
	{
		OutError = FString::Printf(TEXT("Level '%s' belongs to a PIE world; use the pie_* tools instead"), *LevelPath);
	}
	else
	{
		OutError = FString::Printf(TEXT("Loaded level '%s' was not found"), *LevelPath);
		TArray<FString> Candidates;
		for (ULevel* LoadedLevel : World->GetLevels())
		{
			if (LoadedLevel && LoadedLevel->GetOutermost())
			{
				Candidates.Add(LoadedLevel->GetOutermost()->GetName());
			}
		}
		OutError += SuggestNames(Candidates, PackageName);
	}
	return nullptr;
}

AActor* FUnrealMCPUtils::FindActorByIdentity(UWorld* World, const FString& Name, const FString& LevelPath, FString& OutCode, FString& OutError)
{
	if (Name.IsEmpty())
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("name is required");
		return nullptr;
	}

	bool bLevelSpecified = false;
	ULevel* RequestedLevel = FindLoadedLevel(World, LevelPath, bLevelSpecified, OutError);
	if (bLevelSpecified && !RequestedLevel)
	{
		OutCode = TEXT("LevelNotFound");
		return nullptr;
	}

	TArray<AActor*> Matches;
	TArray<AActor*> LabelMatches;
	TArray<FString> Candidates;
	for (ULevel* Level : World->GetLevels())
	{
		if (!Level || (RequestedLevel && Level != RequestedLevel))
		{
			continue;
		}
		for (AActor* Actor : Level->Actors)
		{
			if (!IsValid(Actor))
			{
				continue;
			}
			Candidates.AddUnique(Actor->GetName());
			const FString Label = Actor->GetActorLabel();
			if (!Label.IsEmpty())
			{
				Candidates.AddUnique(Label);
			}
			if (Actor->GetName().Equals(Name, ESearchCase::IgnoreCase))
			{
				Matches.Add(Actor);
			}
			else if (Label.Equals(Name, ESearchCase::IgnoreCase))
			{
				LabelMatches.Add(Actor);
			}
		}
	}
	if (Matches.Num() == 0 && LabelMatches.Num() > 0)
	{
		Matches = LabelMatches;
	}

	if (Matches.Num() == 0)
	{
		OutCode = TEXT("ActorNotFound");
		OutError = FString::Printf(TEXT("Actor '%s' was not found"), *Name);
		Candidates.Sort();
		OutError += SuggestNames(Candidates, Name);
		return nullptr;
	}
	if (Matches.Num() > 1)
	{
		OutCode = TEXT("ActorAmbiguous");
		OutError = FString::Printf(TEXT("Actor name '%s' exists in %d loaded levels; pass level"), *Name, Matches.Num());
		return nullptr;
	}
	return Matches[0];
}

bool FUnrealMCPUtils::MatchesNameFilter(const FString& Value, const FString& Filter)
{
	if (Filter.IsEmpty())
	{
		return true;
	}
	if (Filter.Contains(TEXT("*")) || Filter.Contains(TEXT("?")))
	{
		return Value.MatchesWildcard(Filter);
	}
	return Value.Contains(Filter, ESearchCase::IgnoreCase);
}

UActorComponent* FUnrealMCPUtils::FindActorComponent(AActor* Actor, const FString& ComponentName, FString& OutError)
{
	if (!Actor || ComponentName.IsEmpty())
	{
		return nullptr;
	}
	TInlineComponentArray<UActorComponent*> Components;
	Actor->GetComponents(Components);
	TArray<FString> Names;
	Names.Reserve(Components.Num());
	for (UActorComponent* Component : Components)
	{
		if (Component)
		{
			Names.Add(Component->GetName());
			if (Component->GetName().Equals(ComponentName, ESearchCase::IgnoreCase))
			{
				return Component;
			}
		}
	}
	OutError = FString::Printf(TEXT("Component '%s' was not found on '%s'"), *ComponentName, *Actor->GetName())
		+ FUnrealMCPUtils::SuggestNames(Names, ComponentName);
	return nullptr;
}

TArray<TSharedPtr<FJsonValue>> FUnrealMCPUtils::ListCallableFunctions(const UObject* Target, const FUnrealMCPJsonFieldSet* Fields)
{
	TArray<TSharedPtr<FJsonValue>> Functions;
	if (!Target)
	{
		return Functions;
	}
	TArray<UFunction*> Matched;
	TSet<FName> Seen;
	for (TFieldIterator<UFunction> It(Target->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		UFunction* Function = *It;
		if (!_Utils::Utils_IsCallableFunction(Function) || Seen.Contains(Function->GetFName()))
		{
			continue;
		}
		Seen.Add(Function->GetFName());
		Matched.Add(Function);
	}
	Matched.Sort([](const UFunction& Left, const UFunction& Right)
	{
		return Left.GetName() < Right.GetName();
	});
	Functions.Reserve(Matched.Num());
	for (const UFunction* Function : Matched)
	{
		Functions.Add(MakeShareable(new FJsonValueObject(_Utils::Utils_FunctionToJson(Function, Fields))));
	}
	return Functions;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::FunctionNotFoundDetails(
	const FString& FunctionName,
	const FString& ClassName,
	const TArray<FString>& Candidates)
{
	TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
	Details->SetStringField(TEXT("function"), FunctionName);
	Details->SetStringField(TEXT("class"), ClassName);
	if (Candidates.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Candidates.Num());
		for (const FString& Candidate : Candidates)
		{
			Values.Add(MakeShared<FJsonValueString>(Candidate));
		}
		Details->SetArrayField(TEXT("candidates"), Values);
	}
	return Details;
}

bool FUnrealMCPUtils::InvokeObjectFunction(
	UObject* Target,
	const FString& FunctionName,
	const TSharedPtr<FJsonObject>& Args,
	TSharedPtr<FJsonValue>& OutReturn,
	TSharedPtr<FJsonObject>& OutOutputs,
	FString& OutCode,
	FString& OutError,
	FString* OutResolvedName,
	TArray<FString>* OutCandidates,
	TSharedPtr<FJsonObject>* OutDetails)
{
	OutReturn.Reset();
	OutOutputs = MakeShared<FJsonObject>();
	if (OutResolvedName)
	{
		OutResolvedName->Reset();
	}
	if (OutCandidates)
	{
		OutCandidates->Reset();
	}
	if (!Target)
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("Target is null");
		return false;
	}
	if (FunctionName.IsEmpty())
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("function is required");
		return false;
	}

	UFunction* Function = Target->FindFunction(*FunctionName);
	if (!Function)
	{
		OutCode = TEXT("FunctionNotFound");
		OutError = FString::Printf(TEXT("Function '%s' was not found on %s"), *FunctionName, *Target->GetClass()->GetName());
		TArray<FString> Candidates;
		for (TFieldIterator<UFunction> It(Target->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			const UFunction* Candidate = *It;
			if (!_Utils::Utils_IsCallableFunction(Candidate) || Candidate->HasMetaData(TEXT("Latent")))
			{
				continue;
			}
			Candidates.AddUnique(Candidate->GetName());
		}
		Candidates.Sort();
		const TArray<FString> Matches = SuggestNameMatches(Candidates, FunctionName);
		if (OutCandidates)
		{
			*OutCandidates = Matches;
		}
		if (Matches.Num() > 0)
		{
			OutError += FString::Printf(TEXT(" Did you mean: %s?"), *FString::Join(Matches, TEXT(", ")));
		}
		return false;
	}
	if (!_Utils::Utils_IsCallableFunction(Function))
	{
		OutCode = TEXT("FunctionNotCallable");
		OutError = FString::Printf(TEXT("Function '%s' is a delegate or ubergraph"), *FunctionName);
		return false;
	}
	if (Function->HasMetaData(TEXT("Latent")))
	{
		OutCode = TEXT("FunctionNotCallable");
		OutError = FString::Printf(TEXT("Function '%s' is latent"), *FunctionName);
		return false;
	}

	TMap<FString, FProperty*> ParmByName;
	for (TFieldIterator<FProperty> It(Function, EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		if (It->HasAnyPropertyFlags(CPF_Parm))
		{
			ParmByName.Add(It->GetName(), *It);
		}
	}

	if (Args.IsValid())
	{
		for (const auto& Pair : Args->Values)
		{
			if (!ParmByName.Contains(Pair.Key))
			{
				TArray<FString> Allowed;
				for (const TPair<FString, FProperty*>& Parm : ParmByName)
				{
					if (!Parm.Value->HasAnyPropertyFlags(CPF_ReturnParm))
					{
						Allowed.Add(Parm.Key);
					}
				}
				Allowed.Sort();
				const TArray<FString> Matches = SuggestNameMatches(Allowed, Pair.Key, 5);
				OutCode = TEXT("UnknownArgument");
				OutError = FString::Printf(TEXT("Unknown argument '%s'"), *Pair.Key);
				if (Allowed.Num() > 0)
				{
					OutError += FString::Printf(TEXT(". Allowed: %s"), *FString::Join(Allowed, TEXT(", ")));
				}
				if (Matches.Num() > 0)
				{
					OutError += SuggestNames(Allowed, Pair.Key, 5);
				}
				if (OutDetails)
				{
					TSharedPtr<FJsonObject> Details = NotFoundDetails(TEXT("argument"), Pair.Key, Matches);
					TArray<TSharedPtr<FJsonValue>> AllowedJson;
					for (const FString& Name : Allowed)
					{
						AllowedJson.Add(MakeShared<FJsonValueString>(Name));
					}
					Details->SetArrayField(TEXT("allowed"), AllowedJson);
					*OutDetails = Details;
				}
				return false;
			}
		}
	}

	_Utils::Utils_FunctionParamBuffer ParamBuffer(Function);
	const FString WorldContextName = Function->GetMetaData(TEXT("WorldContext"));
	for (const TPair<FString, FProperty*>& Pair : ParmByName)
	{
		FProperty* Property = Pair.Value;
		if (Property->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			continue;
		}

		const TSharedPtr<FJsonValue>* ArgValue = Args.IsValid() ? Args->Values.Find(Pair.Key) : nullptr;
		if (ArgValue && ArgValue->IsValid())
		{
			if (!ImportPropertyValue(Property, ParamBuffer.GetData(), Target, JsonValueToImportText(*ArgValue), OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			continue;
		}

		if (!WorldContextName.IsEmpty() && Pair.Key.Equals(WorldContextName, ESearchCase::IgnoreCase))
		{
			if (FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
			{
				ObjectProperty->SetObjectPropertyValue_InContainer(ParamBuffer.GetData(), Target);
				continue;
			}
		}

		const FString DefaultMeta = FString::Printf(TEXT("CPP_Default_%s"), *Pair.Key);
		if (Function->HasMetaData(*DefaultMeta))
		{
			if (!ImportPropertyValue(Property, ParamBuffer.GetData(), Target, Function->GetMetaData(*DefaultMeta), OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			continue;
		}

		if (!Property->HasAnyPropertyFlags(CPF_OutParm))
		{
			OutCode = TEXT("MissingArgument");
			OutError = FString::Printf(TEXT("Missing argument '%s'"), *Pair.Key);
			return false;
		}
	}

	Target->ProcessEvent(Function, ParamBuffer.GetData());

	for (const TPair<FString, FProperty*>& Pair : ParmByName)
	{
		FProperty* Property = Pair.Value;
		TSharedPtr<FJsonValue> Value = JsonValueFromExportText(Property, ExportPropertyValue(Property, ParamBuffer.GetData()));
		if (Property->HasAnyPropertyFlags(CPF_ReturnParm))
		{
			OutReturn = Value;
		}
		else if (Property->HasAnyPropertyFlags(CPF_OutParm))
		{
			OutOutputs->SetField(Pair.Key, Value);
		}
	}
	if (OutResolvedName)
	{
		*OutResolvedName = Function->GetName();
	}
	return true;
}

FFrameNumber FUnrealMCPUtils::SecondsToFrame(const UMovieScene* MovieScene, double Seconds)
{
	return (Seconds * MovieScene->GetTickResolution()).GetFrame();
}

double FUnrealMCPUtils::FrameToSeconds(const UMovieScene* MovieScene, FFrameNumber Frame)
{
	return Frame / MovieScene->GetTickResolution();
}

void FUnrealMCPUtils::ReadInclusiveRange(const UMovieScene* MovieScene, const TRange<FFrameNumber>& Range, double& OutStart, double& OutEnd)
{
	const FFrameRate Rate = MovieScene->GetTickResolution();
	OutStart = Range.HasLowerBound() ? Range.GetLowerBoundValue() / Rate : 0.0;
	if (!Range.HasUpperBound())
	{
		OutEnd = OutStart;
		return;
	}

	FFrameNumber EndFrame = Range.GetUpperBoundValue();
	if (Range.GetUpperBound().IsExclusive() && EndFrame.Value > 0)
	{
		EndFrame = EndFrame - 1;
	}
	OutEnd = EndFrame / Rate;
}

void FUnrealMCPUtils::ReadPlaybackRange(const UMovieScene* MovieScene, double& OutStart, double& OutEnd)
{
	ReadInclusiveRange(MovieScene, MovieScene->GetPlaybackRange(), OutStart, OutEnd);
}

FUnrealMCPStatus FUnrealMCPUtils::ValidateInclusiveRange(const UMovieScene* MovieScene, double Start, double End)
{
	if (!FMath::IsFinite(Start) || !FMath::IsFinite(End))
	{
		return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("start and end must be finite seconds"));
	}
	if (SecondsToFrame(MovieScene, End) <= SecondsToFrame(MovieScene, Start))
	{
		return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("end must be greater than start after tick snapping"));
	}
	return FUnrealMCPStatus::Ok();
}

void FUnrealMCPUtils::SetInclusivePlaybackRange(UMovieScene* MovieScene, double Start, double End)
{
	const FFrameNumber StartFrame = SecondsToFrame(MovieScene, Start);
	const FFrameNumber EndFrame = SecondsToFrame(MovieScene, End);
	MovieScene->SetPlaybackRange(TRange<FFrameNumber>(StartFrame, EndFrame + 1));
	MovieScene->GetEditorData().WorkStart = Start;
	MovieScene->GetEditorData().WorkEnd = End;
}

bool FUnrealMCPUtils::ParseCollisionEnabled(const FString& Name, ECollisionEnabled::Type& OutEnabled)
{
	if (Name.Equals(TEXT("no_collision"), ESearchCase::IgnoreCase))
	{
		OutEnabled = ECollisionEnabled::NoCollision;
		return true;
	}
	if (Name.Equals(TEXT("query"), ESearchCase::IgnoreCase))
	{
		OutEnabled = ECollisionEnabled::QueryOnly;
		return true;
	}
	if (Name.Equals(TEXT("physics"), ESearchCase::IgnoreCase))
	{
		OutEnabled = ECollisionEnabled::PhysicsOnly;
		return true;
	}
	if (Name.Equals(TEXT("query_and_physics"), ESearchCase::IgnoreCase))
	{
		OutEnabled = ECollisionEnabled::QueryAndPhysics;
		return true;
	}
	return false;
}

FString FUnrealMCPUtils::CollisionEnabledToString(ECollisionEnabled::Type Enabled)
{
	switch (Enabled)
	{
	case ECollisionEnabled::QueryOnly:
		return TEXT("query");
	case ECollisionEnabled::PhysicsOnly:
		return TEXT("physics");
	case ECollisionEnabled::QueryAndPhysics:
		return TEXT("query_and_physics");
	case ECollisionEnabled::NoCollision:
	default:
		return TEXT("no_collision");
	}
}

bool FUnrealMCPUtils::ParseCollisionChannel(const FString& Name, ECollisionChannel& OutChannel)
{
	if (Name.Equals(TEXT("visibility"), ESearchCase::IgnoreCase)) { OutChannel = ECC_Visibility; return true; }
	if (Name.Equals(TEXT("camera"), ESearchCase::IgnoreCase)) { OutChannel = ECC_Camera; return true; }
	if (Name.Equals(TEXT("world_static"), ESearchCase::IgnoreCase)) { OutChannel = ECC_WorldStatic; return true; }
	if (Name.Equals(TEXT("world_dynamic"), ESearchCase::IgnoreCase)) { OutChannel = ECC_WorldDynamic; return true; }
	if (Name.Equals(TEXT("pawn"), ESearchCase::IgnoreCase)) { OutChannel = ECC_Pawn; return true; }
	if (Name.Equals(TEXT("physics_body"), ESearchCase::IgnoreCase)) { OutChannel = ECC_PhysicsBody; return true; }
	if (Name.Equals(TEXT("vehicle"), ESearchCase::IgnoreCase)) { OutChannel = ECC_Vehicle; return true; }
	if (Name.Equals(TEXT("destructible"), ESearchCase::IgnoreCase)) { OutChannel = ECC_Destructible; return true; }
	return false;
}

bool FUnrealMCPUtils::ParseCollisionResponse(const FString& Name, ECollisionResponse& OutResponse)
{
	if (Name.Equals(TEXT("ignore"), ESearchCase::IgnoreCase)) { OutResponse = ECR_Ignore; return true; }
	if (Name.Equals(TEXT("overlap"), ESearchCase::IgnoreCase)) { OutResponse = ECR_Overlap; return true; }
	if (Name.Equals(TEXT("block"), ESearchCase::IgnoreCase)) { OutResponse = ECR_Block; return true; }
	return false;
}

FString FUnrealMCPUtils::CollisionResponseToString(ECollisionResponse Response)
{
	switch (Response)
	{
	case ECR_Overlap:
		return TEXT("overlap");
	case ECR_Block:
		return TEXT("block");
	case ECR_Ignore:
	default:
		return TEXT("ignore");
	}
}
