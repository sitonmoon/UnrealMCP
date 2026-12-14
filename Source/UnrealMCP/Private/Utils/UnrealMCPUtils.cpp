#include "Utils/UnrealMCPUtils.h"

#include "BehaviorTree/Blackboard/BlackboardKeyType.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Class.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Enum.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_NativeEnum.h"
#include "BehaviorTree/Blackboard/BlackboardKeyType_Object.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "ImageUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#include "Misc/Base64.h"
#include "Modules/ModuleManager.h"
#include "Internationalization/Regex.h"
#include "Internationalization/StringTable.h"
#include "Internationalization/StringTableCore.h"
#include "UnrealClient.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

#include "Animation/Skeleton.h"
#include "Animation/AnimBlueprint.h"
#include "EditorFramework/AssetImportData.h"
#include "EditorReimportHandler.h"
#include "Engine/Texture.h"
#include "Factories/TextureFactory.h"
#include "Misc/FileHelper.h"
#include "PixelFormat.h"
#include "Animation/WidgetAnimation.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/ReferencerFinder.h"
#include "EditorModeManager.h"
#include "EditorModes.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/MapBuildDataRegistry.h"
#include "FileHelpers.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "MovieScene.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "AssetImportTask.h"
#include "Factories/Factory.h"
#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetTree.h"
#include "Components/NamedSlotInterface.h"
#include "Components/PanelSlot.h"
#include "Components/PanelWidget.h"
#include "Components/SplineComponent.h"
#include "Components/Widget.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "EditorBuildUtils.h"
#include "Engine/Blueprint.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/UserDefinedStruct.h"
#include "HAL/FileManager.h"
#include "ISourceControlModule.h"
#include "ISourceControlProvider.h"
#include "JsonObjectConverter.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet2/Kismet2NameValidators.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Logging/TokenizedMessage.h"
#include "Misc/UObjectToken.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ObjectTools.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "SourceControlHelpers.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/Package.h"
#include "UObject/TextProperty.h"
#include "UObject/UnrealType.h"
#include "WidgetBlueprint.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Animation/AnimationAsset.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "PreviewScene.h"
#include "RenderingThread.h"
#include "Utils/UnrealMCPUtilsShared.h"

DEFINE_LOG_CATEGORY(LogUnrealMCP);

namespace _Utils
{
const int32 GMaxAssetTags = 256;

FCriticalSection GCancelCS;

FString GCurrentRequestId;

FString GCancelTargetId;

bool GCancelLatch = false;

bool GCheckoutJournalActive = false;

TArray<FCheckoutJournalEntry> GCheckoutJournal;

FString NormalizePathSlashes(FString Path){
		Path.ReplaceInline(TEXT("\\"), TEXT("/"));
		return Path;
	}

UObject* FindTypeByName(UClass* TypeClass, const FString& InName){
		if (InName.IsEmpty() || !TypeClass)
		{
			return nullptr;
		}

		if (UObject* Loaded = StaticLoadObject(TypeClass, nullptr, *InName, nullptr, LOAD_NoWarn | LOAD_Quiet))
		{
			return Loaded;
		}

		if (UObject* Found = FindObject<UObject>(ANY_PACKAGE, *InName))
		{
			if (Found->IsA(TypeClass))
			{
				return Found;
			}
		}

		const FString ShortName = FPackageName::ObjectPathToObjectName(InName);
		if (UObject* Found = FindObject<UObject>(ANY_PACKAGE, *ShortName))
		{
			if (Found->IsA(TypeClass))
			{
				return Found;
			}
		}

		return nullptr;
	}
}

FString FUnrealMCPUtils::JsonToString(const TSharedPtr<FJsonObject>& Object)
{
	FString Output;
	if (!Object.IsValid())
	{
		return TEXT("{}");
	}
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Output);
	FJsonSerializer::Serialize(Object.ToSharedRef(), Writer);
	return Output;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::StringToJson(const FString& JsonString, FString& OutError)
{
	TSharedPtr<FJsonObject> Object;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
	{
		OutError = TEXT("Invalid JSON");
		return nullptr;
	}
	return Object;
}

FString FUnrealMCPUtils::GetStringParam(const TSharedPtr<FJsonObject>& Params, const FString& Key, const FString& DefaultValue)
{
	if (!Params.IsValid())
	{
		return DefaultValue;
	}
	FString Value;
	if (Params->TryGetStringField(Key, Value))
	{
		return Value;
	}
	return DefaultValue;
}

bool FUnrealMCPUtils::GetBoolParam(const TSharedPtr<FJsonObject>& Params, const FString& Key, bool bDefaultValue)
{
	if (!Params.IsValid())
	{
		return bDefaultValue;
	}
	bool bValue = bDefaultValue;
	if (Params->TryGetBoolField(Key, bValue))
	{
		return bValue;
	}
	return bDefaultValue;
}

int32 FUnrealMCPUtils::GetIntParam(const TSharedPtr<FJsonObject>& Params, const FString& Key, int32 DefaultValue)
{
	if (!Params.IsValid())
	{
		return DefaultValue;
	}
	double Number = DefaultValue;
	if (Params->TryGetNumberField(Key, Number))
	{
		return static_cast<int32>(Number);
	}
	return DefaultValue;
}

bool FUnrealMCPUtils::TryReadPresentInt(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	bool& bPresent,
	int32& OutValue,
	FString& OutError)
{
	bPresent = false;
	if (!Params.IsValid() || !Params->HasField(Key))
	{
		return true;
	}
	double Number = 0.0;
	if (!Params->TryGetNumberField(Key, Number) || !FMath::IsFinite(Number))
	{
		OutError = FString::Printf(TEXT("%s must be an integer"), *Key);
		return false;
	}
	const double Rounded = FMath::RoundToDouble(Number);
	if (!FMath::IsNearlyEqual(Number, Rounded))
	{
		OutError = FString::Printf(TEXT("%s must be an integer"), *Key);
		return false;
	}
	OutValue = static_cast<int32>(Rounded);
	bPresent = true;
	return true;
}

bool FUnrealMCPUtils::TryReadPresentBool(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	bool& bPresent,
	bool& OutValue,
	FString& OutError)
{
	bPresent = false;
	if (!Params.IsValid() || !Params->HasField(Key))
	{
		return true;
	}
	if (!Params->TryGetBoolField(Key, OutValue))
	{
		OutError = FString::Printf(TEXT("%s must be a bool"), *Key);
		return false;
	}
	bPresent = true;
	return true;
}

bool FUnrealMCPUtils::TryReadPresentNumber(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	bool& bPresent,
	double& OutValue,
	FString& OutError)
{
	bPresent = false;
	if (!Params.IsValid() || !Params->HasField(Key))
	{
		return true;
	}
	double Number = 0.0;
	if (!Params->TryGetNumberField(Key, Number) || !FMath::IsFinite(Number))
	{
		OutError = FString::Printf(TEXT("%s must be a number"), *Key);
		return false;
	}
	OutValue = Number;
	bPresent = true;
	return true;
}

bool FUnrealMCPUtils::TryReadPresentString(
	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	bool& bPresent,
	FString& OutValue,
	FString& OutError)
{
	bPresent = false;
	if (!Params.IsValid() || !Params->HasField(Key))
	{
		return true;
	}
	const TSharedPtr<FJsonValue> Field = Params->TryGetField(Key);
	if (!Field.IsValid() || Field->Type != EJson::String)
	{
		OutError = FString::Printf(TEXT("%s must be a string"), *Key);
		return false;
	}
	bPresent = true;
	OutValue = Field->AsString();
	return true;
}

double FUnrealMCPUtils::GetNumberParam(const TSharedPtr<FJsonObject>& Params, const FString& Key, double DefaultValue)
{
	if (!Params.IsValid())
	{
		return DefaultValue;
	}
	double Number = DefaultValue;
	if (Params->TryGetNumberField(Key, Number))
	{
		return Number;
	}
	return DefaultValue;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::GetObjectParam(const TSharedPtr<FJsonObject>& Params, const FString& Key)
{
	if (!Params.IsValid())
	{
		return nullptr;
	}
	const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
	if (Params->TryGetObjectField(Key, ObjectPtr) && ObjectPtr)
	{
		return *ObjectPtr;
	}
	return nullptr;
}

TArray<FString> FUnrealMCPUtils::GetStringArrayParam(const TSharedPtr<FJsonObject>& Params, const FString& Key)
{
	TArray<FString> Result;
	if (!Params.IsValid())
	{
		return Result;
	}

	FString Single;
	if (Params->TryGetStringField(Key, Single))
	{
		Single.TrimStartAndEndInline();
		if (!Single.IsEmpty())
		{
			Result.Add(Single);
		}
		return Result;
	}

	const TArray<TSharedPtr<FJsonValue>>* ArrayPtr = nullptr;
	if (Params->TryGetArrayField(Key, ArrayPtr) && ArrayPtr)
	{
		for (const TSharedPtr<FJsonValue>& Value : *ArrayPtr)
		{
			if (!Value.IsValid() || Value->Type != EJson::String)
			{
				continue;
			}
			FString Item = Value->AsString();
			Item.TrimStartAndEndInline();
			if (!Item.IsEmpty())
			{
				Result.Add(Item);
			}
		}
	}
	return Result;
}

bool FUnrealMCPUtils::ParseJsonFieldSet(	const TSharedPtr<FJsonObject>& Params,
	const FString& Key,
	const TArray<FString>& AllowedFields,
	FUnrealMCPJsonFieldSet& OutFields,
	FString& OutError)
{
	OutFields = FUnrealMCPJsonFieldSet();
	if (!Params.IsValid() || !Params->HasField(Key))
	{
		return true;
	}
	if (!Params->HasTypedField<EJson::Array>(Key) && !Params->HasTypedField<EJson::String>(Key))
	{
		OutError = FString::Printf(TEXT("%s must be an array of field names"), *Key);
		return false;
	}

	const TArray<FString> Requested = GetStringArrayParam(Params, Key);
	if (Requested.Num() == 0)
	{
		return true;
	}

	OutFields.bAll = false;
	for (const FString& Field : Requested)
	{
		if (Field == TEXT("*"))
		{
			OutFields.bAll = true;
			OutFields.Fields.Reset();
			return true;
		}
		if (!AllowedFields.Contains(Field))
		{
			OutError = FString::Printf(
				TEXT("Unknown field '%s' in %s. Allowed: %s"),
				*Field,
				*Key,
				*FString::Join(AllowedFields, TEXT(", ")));
			OutError += SuggestNames(AllowedFields, Field, 5);
			return false;
		}
		OutFields.Fields.Add(Field);
	}
	return true;
}

TArray<TSharedPtr<FJsonValue>> FUnrealMCPUtils::PageJsonValues(
	const TArray<TSharedPtr<FJsonValue>>& Values,
	int32 Offset,
	int32 Limit,
	int32* OutTotal)
{
	if (OutTotal)
	{
		*OutTotal = Values.Num();
	}
	const int32 Start = FMath::Clamp(Offset, 0, Values.Num());
	const int32 End = Limit > 0 ? FMath::Min(Values.Num(), Start + Limit) : Values.Num();
	TArray<TSharedPtr<FJsonValue>> Page;
	Page.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		Page.Add(Values[Index]);
	}
	return Page;
}

void FUnrealMCPUtils::ApplyArrayPaging(
	const TSharedPtr<FJsonObject>& Payload,
	const TCHAR* Field,
	const TSharedPtr<FJsonObject>& Params)
{
	if (!Payload.IsValid() || !Field)
	{
		return;
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Payload->TryGetArrayField(Field, Values) || !Values)
	{
		return;
	}
	const int32 Offset = FMath::Max(0, GetIntParam(Params, TEXT("offset"), 0));
	const int32 Limit = FMath::Clamp(GetIntParam(Params, TEXT("limit"), 0), 0, 2000);
	ApplyArrayPaging(Payload, Field, Offset, Limit);
}

void FUnrealMCPUtils::ApplyArrayPaging(
	const TSharedPtr<FJsonObject>& Payload,
	const TCHAR* Field,
	int32 Offset,
	int32 Limit)
{
	if (!Payload.IsValid() || !Field)
	{
		return;
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Payload->TryGetArrayField(Field, Values) || !Values)
	{
		return;
	}
	int32 Total = 0;
	const TArray<TSharedPtr<FJsonValue>> Page = PageJsonValues(
		*Values, FMath::Max(0, Offset), FMath::Max(0, Limit), &Total);
	Payload->SetArrayField(Field, Page);
	const int32 EffectiveOffset = FMath::Min(FMath::Max(0, Offset), Total);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), FMath::Max(0, Limit));
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Page.Num() < Total);
}

FString FUnrealMCPUtils::JoinMessages(const TArray<FString>& Messages, int32 MaxItems)
{
	TArray<FString> Shown = Messages;
	const int32 Extra = Shown.Num() - MaxItems;
	if (Extra > 0)
	{
		Shown.SetNum(MaxItems);
		Shown.Add(FString::Printf(TEXT("... and %d more"), Extra));
	}
	return FString::Join(Shown, TEXT("; "));
}

FUnrealMCPDirtyGuard::FUnrealMCPDirtyGuard(const UObject* Object)
{
	UPackage* Outer = Object ? Object->GetOutermost() : nullptr;
	Package = Outer;
	bWasDirty = Outer && Outer->IsDirty();
}

void FUnrealMCPDirtyGuard::Restore()
{
	UPackage* Outer = Package.Get();
	if (!bWasDirty && Outer && Outer->IsDirty())
	{
		Outer->SetDirtyFlag(false);
	}
}

static FString ComponentCreationMethodName(EComponentCreationMethod Method)
{
	switch (Method)
	{
	case EComponentCreationMethod::Native:
		return TEXT("native");
	case EComponentCreationMethod::SimpleConstructionScript:
		return TEXT("construction");
	case EComponentCreationMethod::UserConstructionScript:
		return TEXT("user");
	case EComponentCreationMethod::Instance:
		return TEXT("instance");
	default:
		return TEXT("user");
	}
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::ActorComponentToJson(const AActor* Actor, const UActorComponent* Component)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	const USceneComponent* SceneComponent = Cast<USceneComponent>(Component);
	const USceneComponent* ParentComponent = SceneComponent ? SceneComponent->GetAttachParent() : nullptr;
	const bool bSameOwner = ParentComponent && Actor && ParentComponent->GetOwner() == Actor;
	Json->SetStringField(TEXT("name"), Component ? Component->GetName() : FString());
	Json->SetStringField(TEXT("class"), Component && Component->GetClass() ? Component->GetClass()->GetPathName() : FString());
	Json->SetStringField(TEXT("parent"), bSameOwner ? ParentComponent->GetName() : FString());
	Json->SetBoolField(TEXT("is_root"), Actor && Component && Actor->GetRootComponent() == Component);
	Json->SetBoolField(TEXT("is_scene"), SceneComponent != nullptr);
	Json->SetStringField(TEXT("creation"), Component ? ComponentCreationMethodName(Component->CreationMethod) : FString());
	return Json;
}

void FUnrealMCPUtils::CollectSortedComponents(const AActor* Actor, TArray<UActorComponent*>& OutComponents)
{
	OutComponents.Reset();
	if (!Actor)
	{
		return;
	}
	TInlineComponentArray<UActorComponent*> Components;
	Actor->GetComponents(Components);
	OutComponents.Reserve(Components.Num());
	for (UActorComponent* Component : Components)
	{
		if (IsValid(Component))
		{
			OutComponents.Add(Component);
		}
	}
	OutComponents.Sort([](const UActorComponent& Left, const UActorComponent& Right)
	{
		return Left.GetFName().LexicalLess(Right.GetFName());
	});
}

void FUnrealMCPUtils::WriteComponentPage(
	AActor* Actor,
	const TSharedPtr<FJsonObject>& Params,
	int32 Offset,
	int32 Limit,
	const FUnrealMCPJsonFieldSet& Fields,
	TSharedPtr<FJsonObject>& Payload)
{
	constexpr int32 MaxComponents = 100;
	TArray<UActorComponent*> Components;
	CollectSortedComponents(Actor, Components);
	const int32 Total = Components.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 EffectiveLimit = Limit > 0 ? FMath::Min(Limit, MaxComponents) : MaxComponents;
	const int32 End = FMath::Min(Total, Start + EffectiveLimit);
	TArray<TSharedPtr<FJsonValue>> Rows;
	Rows.Reserve(End - Start);
	for (int32 Index = Start; Index < End; ++Index)
	{
		TSharedPtr<FJsonObject> Row = ActorComponentToJson(Actor, Components[Index]);
		for (const TCHAR* Field : { TEXT("name"), TEXT("class"), TEXT("parent"), TEXT("is_root"), TEXT("is_scene"), TEXT("creation") })
		{
			if (!Fields.Matches(Field))
			{
				Row->RemoveField(Field);
			}
		}
		Rows.Add(MakeShareable(new FJsonValueObject(Row)));
	}
	Payload->SetArrayField(TEXT("components"), Rows);
	Payload->SetNumberField(TEXT("components_total"), Total);
	Payload->SetNumberField(TEXT("components_offset"), Start);
	Payload->SetNumberField(TEXT("components_limit"), Limit);
	Payload->SetNumberField(TEXT("components_count"), Rows.Num());
	Payload->SetBoolField(TEXT("components_truncated"), End < Total || Start > 0);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Rows.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Total);
}

FUnrealMCPResult FUnrealMCPUtils::ActorNotFoundError(
	UWorld* World, const FString& Name, const FString& LevelPath, const FString& Message)
{
	TArray<FString> Candidates;
	if (World)
	{
		constexpr int32 MaxScannedActors = 5000;
		int32 Scanned = 0;
		for (ULevel* Level : World->GetLevels())
		{
			if (!Level || Scanned >= MaxScannedActors)
			{
				continue;
			}
			for (AActor* Actor : Level->Actors)
			{
				if (Scanned >= MaxScannedActors)
				{
					break;
				}
				if (!IsValid(Actor))
				{
					continue;
				}
				++Scanned;
				Candidates.AddUnique(Actor->GetName());
				Candidates.AddUnique(Actor->GetActorLabel());
			}
		}
	}
	TSharedPtr<FJsonObject> Details = NotFoundDetails(
		TEXT("actor"), Name, SuggestNameMatches(Candidates, Name, 5));
	if (!LevelPath.IsEmpty())
	{
		Details->SetStringField(TEXT("level"), LevelPath);
	}
	Details->SetStringField(
		TEXT("hint"),
		TEXT("Use level_search_actors to list object names and labels; labels are accepted."));
	return FUnrealMCPResult::Error(TEXT("ActorNotFound"), Message, Details);
}

FUnrealMCPResult FUnrealMCPUtils::RejectEditorBusy()
{
	if (IsPlayActive())
	{
		return FUnrealMCPResult::Error(
			TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
	}
	if (GEditor && GEditor->IsLightingBuildCurrentlyRunning())
	{
		return FUnrealMCPResult::Error(
			TEXT("LightingBuildInProgress"), TEXT("Static lighting build is currently running"));
	}
	if (FEditorBuildUtils::IsBuildCurrentlyRunning())
	{
		return FUnrealMCPResult::Error(
			TEXT("LightingBuildInProgress"), TEXT("An editor build is currently running"));
	}
	return FUnrealMCPResult::Ok();
}

FUnrealMCPResult FUnrealMCPUtils::RejectIfBuildRunning()
{
	if (GEditor && GEditor->IsLightingBuildCurrentlyRunning())
	{
		return FUnrealMCPResult::Error(TEXT("LightingBuildInProgress"), TEXT("Static lighting build is currently running"));
	}
	if (FEditorBuildUtils::IsBuildCurrentlyRunning())
	{
		return FUnrealMCPResult::Error(TEXT("LightingBuildInProgress"), TEXT("An editor build is currently running"));
	}
	return FUnrealMCPResult::Ok();
}

bool FUnrealMCPUtils::IsPackageOnDisk(const UPackage* Package)
{
	if (!Package)
	{
		return false;
	}
	const FString PackageName = Package->GetName();
	if (!FPackageName::IsValidLongPackageName(PackageName, false))
	{
		return false;
	}
	return FPackageName::DoesPackageExist(PackageName);
}

bool FUnrealMCPUtils::ParseTraceChannel(const FString& Name, ECollisionChannel& OutChannel)
{
	if (Name.IsEmpty() || Name.Equals(TEXT("visibility"), ESearchCase::IgnoreCase))
	{
		OutChannel = ECC_Visibility;
		return true;
	}
	if (Name.Equals(TEXT("camera"), ESearchCase::IgnoreCase))
	{
		OutChannel = ECC_Camera;
		return true;
	}
	if (Name.Equals(TEXT("world_static"), ESearchCase::IgnoreCase))
	{
		OutChannel = ECC_WorldStatic;
		return true;
	}
	if (Name.Equals(TEXT("world_dynamic"), ESearchCase::IgnoreCase))
	{
		OutChannel = ECC_WorldDynamic;
		return true;
	}
	return false;
}

FUnrealMCPResult FUnrealMCPUtils::AssetLoadFailed(
	const TSharedPtr<FJsonObject>& Params, const FString& Message)
{
	const FString Path = GetStringParam(Params, TEXT("path"));
	FString LookupError;
	TArray<FString> Suggestions;
	FindAssetData(Path, LookupError, Suggestions);
	return FUnrealMCPResult::Error(
		TEXT("AssetNotFound"),
		Message,
		AssetNotFoundDetails(Path, Suggestions));
}

FUnrealMCPResult FUnrealMCPUtils::ActorLookupError(
	UWorld* World, const TSharedPtr<FJsonObject>& Params, const FString& Error)
{
	return ActorNotFoundError(
		World,
		GetStringParam(Params, TEXT("name")),
		GetStringParam(Params, TEXT("level")),
		Error);
}

FUnrealMCPCheckoutGuard::FUnrealMCPCheckoutGuard() = default;

FUnrealMCPCheckoutGuard::~FUnrealMCPCheckoutGuard()
{
	if (!bCommitted)
	{
		Revert();
	}
}

void FUnrealMCPCheckoutGuard::Capture(UPackage* InPackage)
{
	Package = InPackage;
	bWasDirty = InPackage && InPackage->IsDirty();
	if (!InPackage)
	{
		return;
	}
	FString Filename;
	if (!FPackageName::DoesPackageExist(InPackage->GetName(), nullptr, &Filename))
	{
		return;
	}
	// Revert only files this call made writable; a package already checked out belongs to the caller.
	if (IFileManager::Get().FileExists(*Filename) && IFileManager::Get().IsReadOnly(*Filename))
	{
		FilesToRevert.Add(Filename);
	}
}

void FUnrealMCPCheckoutGuard::Revert()
{
	if (FilesToRevert.Num() > 0)
	{
		USourceControlHelpers::RevertFiles(FilesToRevert, true);
		FilesToRevert.Reset();
	}
	UPackage* Outer = Package.Get();
	if (!bWasDirty && Outer && Outer->IsDirty())
	{
		Outer->SetDirtyFlag(false);
	}
	bCommitted = true;
}

void FUnrealMCPUtils::SetCurrentRequestId(const FString& RequestId)
{
	FScopeLock Lock(&_Utils::GCancelCS);
	_Utils::GCurrentRequestId = RequestId;
	_Utils::GCancelTargetId.Reset();
	_Utils::GCancelLatch = false;
}

void FUnrealMCPUtils::ClearCurrentRequestId()
{
	FScopeLock Lock(&_Utils::GCancelCS);
	_Utils::GCurrentRequestId.Reset();
	_Utils::GCancelTargetId.Reset();
	_Utils::GCancelLatch = false;
}

void FUnrealMCPUtils::BeginCheckoutJournal()
{
	_Utils::GCheckoutJournalActive = true;
	_Utils::GCheckoutJournal.Reset();
}

void FUnrealMCPUtils::CommitCheckoutJournal()
{
	_Utils::GCheckoutJournalActive = false;
	_Utils::GCheckoutJournal.Reset();
}

void FUnrealMCPUtils::RecordCheckout(UPackage* Package, const FString& Filename, bool bWasReadOnly)
{
	if (!_Utils::GCheckoutJournalActive || !Package || Filename.IsEmpty())
	{
		return;
	}
	_Utils::FCheckoutJournalEntry& Entry = _Utils::GCheckoutJournal.AddDefaulted_GetRef();
	Entry.Filename = Filename;
	Entry.Package = Package;
	Entry.bWasDirty = Package->IsDirty();
	Entry.bWasReadOnly = bWasReadOnly;
}

void FUnrealMCPUtils::RollbackCheckoutJournal()
{
	_Utils::GCheckoutJournalActive = false;
	TSet<FString> FilesToRevert;
	for (const _Utils::FCheckoutJournalEntry& Entry : _Utils::GCheckoutJournal)
	{
		UPackage* Package = Entry.Package.Get();
		// A package that is no longer dirty was saved by this request: keep the write.
		const bool bSaved = Package && !Package->IsDirty();
		if (Entry.bWasReadOnly && !bSaved)
		{
			FilesToRevert.Add(Entry.Filename);
		}
		if (Package && !Entry.bWasDirty && Package->IsDirty())
		{
			Package->SetDirtyFlag(false);
		}
	}
	_Utils::GCheckoutJournal.Reset();
	if (FilesToRevert.Num() > 0)
	{
		USourceControlHelpers::RevertFiles(FilesToRevert.Array(), true);
	}
}

bool FUnrealMCPUtils::RequestCancel(const FString& RequestId)
{
	FScopeLock Lock(&_Utils::GCancelCS);
	if (_Utils::GCurrentRequestId.IsEmpty() || _Utils::GCurrentRequestId != RequestId)
	{
		return false;
	}
	_Utils::GCancelTargetId = RequestId;
	return true;
}

bool FUnrealMCPUtils::ConsumeCancelRequest()
{
	FScopeLock Lock(&_Utils::GCancelCS);
	if (_Utils::GCancelLatch)
	{
		return true;
	}
	if (!_Utils::GCurrentRequestId.IsEmpty() && _Utils::GCancelTargetId == _Utils::GCurrentRequestId)
	{
		_Utils::GCancelLatch = true;
		return true;
	}
	return false;
}

TArray<FString> FUnrealMCPUtils::SuggestNameMatches(const TArray<FString>& Candidates, const FString& Wanted, int32 MaxItems){
	const auto Normalize = [](const FString& Value)
	{
		FString Result;
		for (const TCHAR Char : Value)
		{
			if (FChar::IsAlnum(Char))
			{
				Result.AppendChar(FChar::ToLower(Char));
			}
		}
		return Result;
	};

	TArray<FString> Matches;
	const FString Target = Normalize(Wanted);
	if (Target.Len() < 2 || MaxItems <= 0)
	{
		return Matches;
	}

	for (const FString& Candidate : Candidates)
	{
		if (Normalize(Candidate) == Target)
		{
			Matches.AddUnique(Candidate);
		}
	}
	for (int32 Pass = 0; Pass < 2 && Matches.Num() < MaxItems; ++Pass)
	{
		for (const FString& Candidate : Candidates)
		{
			const FString Normalized = Normalize(Candidate);
			if (Normalized.Len() < 2)
			{
				continue;
			}
			const bool bMatch = Pass == 0
				? Normalized.StartsWith(Target)
				: (Normalized.Contains(Target) || Target.Contains(Normalized));
			if (bMatch)
			{
				Matches.AddUnique(Candidate);
				if (Matches.Num() >= MaxItems)
				{
					break;
				}
			}
		}
	}
	if (Matches.Num() == 0)
	{
		// Catch near misses such as BeginPlai vs BeginPlay and Bone00 vs Bone003.
		const int32 MinPrefix = FMath::Max(3, FMath::CeilToInt(Target.Len() * 0.6f));
		for (const FString& Candidate : Candidates)
		{
			const FString Normalized = Normalize(Candidate);
			if (Normalized.Len() < 2 || FMath::Abs(Normalized.Len() - Target.Len()) > 3)
			{
				continue;
			}
			int32 Common = 0;
			const int32 Max = FMath::Min(Normalized.Len(), Target.Len());
			while (Common < Max && Normalized[Common] == Target[Common])
			{
				++Common;
			}
			if (Common >= MinPrefix)
			{
				Matches.AddUnique(Candidate);
				if (Matches.Num() >= MaxItems)
				{
					break;
				}
			}
		}
	}
	if (Matches.Num() > MaxItems)
	{
		Matches.SetNum(MaxItems);
	}
	return Matches;
}

FString FUnrealMCPUtils::SuggestNames(const TArray<FString>& Candidates, const FString& Wanted, int32 MaxItems)
{
	const TArray<FString> Matches = SuggestNameMatches(Candidates, Wanted, MaxItems);
	if (Matches.Num() == 0)
	{
		return FString();
	}
	return FString::Printf(TEXT(" Did you mean: %s?"), *FString::Join(Matches, TEXT(", ")));
}

TArray<FString> FUnrealMCPUtils::SkeletonBoneNames(const USkeleton* Skeleton)
{
	TArray<FString> Names;
	if (!Skeleton)
	{
		return Names;
	}
	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
	Names.Reserve(RefSkeleton.GetNum());
	for (int32 Index = 0; Index < RefSkeleton.GetNum(); ++Index)
	{
		Names.Add(RefSkeleton.GetBoneName(Index).ToString());
	}
	return Names;
}

FString FUnrealMCPUtils::SuggestBoneNames(const USkeleton* Skeleton, const FString& BoneName)
{
	return SuggestNames(SkeletonBoneNames(Skeleton), BoneName);
}

const TArray<FString>* FUnrealMCPUtils::GetMethodNames(const FString& Namespace)
{
	return MethodCatalog().Find(Namespace);
}

FUnrealMCPResult FUnrealMCPUtils::MethodNotFoundError(const FString& Namespace, const FString& Method)
{
	const TArray<FString>* Candidates = GetMethodNames(Namespace);
	const TArray<FString> Matches = Candidates ? SuggestNameMatches(*Candidates, Method, 5) : TArray<FString>();
	FString Message = FString::Printf(TEXT("Unknown %s method '%s'"), *Namespace, *Method);
	if (Matches.Num() > 0)
	{
		Message += FString::Printf(TEXT(" Did you mean: %s?"), *FString::Join(Matches, TEXT(", ")));
	}
	return FUnrealMCPResult::Error(TEXT("MethodNotFound"), Message, NotFoundDetails(TEXT("method"), Method, Matches));
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::ProjectObject(
	const TSharedPtr<FJsonObject>& Source,
	const FUnrealMCPJsonFieldSet& Fields)
{
	TSharedPtr<FJsonObject> Projected = MakeShared<FJsonObject>();
	if (!Source.IsValid())
	{
		return Projected;
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Source->Values)
	{
		if (Fields.Matches(*Pair.Key))
		{
			Projected->SetField(Pair.Key, Pair.Value);
		}
	}
	return Projected;
}

bool FUnrealMCPUtils::ParseMatchMode(const FString& Text, EUnrealMCPMatchMode& OutMode)
{	const FString Mode = Text.ToLower();
	if (Mode.IsEmpty() || Mode == TEXT("eq"))
	{
		OutMode = EUnrealMCPMatchMode::Eq;
		return true;
	}
	if (Mode == TEXT("contains"))
	{
		OutMode = EUnrealMCPMatchMode::Contains;
		return true;
	}
	if (Mode == TEXT("regex"))
	{
		OutMode = EUnrealMCPMatchMode::Regex;
		return true;
	}
	return false;
}

bool FUnrealMCPUtils::JsonValueMatches(
	const TSharedPtr<FJsonValue>& Actual,
	const TSharedPtr<FJsonValue>& Expected,
	EUnrealMCPMatchMode Mode,
	bool bCaseSensitive,
	FString& OutError)
{
	if (!Actual.IsValid() || !Expected.IsValid())
	{
		OutError = TEXT("value comparison requires both sides");
		return false;
	}
	const ESearchCase::Type SearchCase =
		bCaseSensitive ? ESearchCase::CaseSensitive : ESearchCase::IgnoreCase;
	auto NormalizeReference = [](FString Value)
	{
		int32 Dot = INDEX_NONE;
		if (Value.FindLastChar(TEXT('.'), Dot))
		{
			Value = Value.Left(Dot);
		}
		return Value;
	};
	auto StringValue = [](const TSharedPtr<FJsonValue>& Value, FString& Out)
	{
		if (!Value.IsValid())
		{
			return false;
		}
		if (Value->Type == EJson::String)
		{
			Out = Value->AsString();
			return true;
		}
		if (Value->Type == EJson::Object && Value->AsObject().IsValid())
		{
			return Value->AsObject()->TryGetStringField(TEXT("path"), Out);
		}
		return false;
	};

	if (Mode == EUnrealMCPMatchMode::Eq)
	{
		if (Expected->Type == EJson::String)
		{
			FString ActualText;
			if (!StringValue(Actual, ActualText))
			{
				return false;
			}
			return ActualText.Equals(Expected->AsString(), SearchCase)
				|| NormalizeReference(ActualText).Equals(
					NormalizeReference(Expected->AsString()), SearchCase);
		}
		if (Expected->Type == EJson::Number)
		{
			return Actual->Type == EJson::Number
				&& FMath::IsNearlyEqual(Actual->AsNumber(), Expected->AsNumber(), 1e-4);
		}
		if (Expected->Type == EJson::Boolean)
		{
			return Actual->Type == EJson::Boolean
				&& Actual->AsBool() == Expected->AsBool();
		}
		return false;
	}

	if (Expected->Type != EJson::String)
	{
		OutError = TEXT("contains and regex require a string value");
		return false;
	}
	FString ActualText;
	if (!StringValue(Actual, ActualText))
	{
		return false;
	}
	const FString Wanted = Expected->AsString();
	if (Mode == EUnrealMCPMatchMode::Contains)
	{
		return ActualText.Contains(Wanted, SearchCase)
			|| NormalizeReference(ActualText).Contains(NormalizeReference(Wanted), SearchCase);
	}
	const FString PatternText = bCaseSensitive ? Wanted : FString::Printf(TEXT("(?i)%s"), *Wanted);
	FRegexPattern Pattern(PatternText);
	FRegexMatcher Matcher(Pattern, ActualText);
	return Matcher.FindNext();
}

bool FUnrealMCPUtils::ReadPropertyFilters(
	const TSharedPtr<FJsonObject>& Params,
	TArray<TPair<FString, TSharedPtr<FJsonValue>>>& OutFilters,
	FString& OutError)
{
	OutFilters.Reset();
	const TSharedPtr<FJsonObject> Multiple = GetObjectParam(Params, TEXT("properties"));
	const FString Single = GetStringParam(Params, TEXT("property")).TrimStartAndEnd();
	if (Multiple.IsValid() && Multiple->Values.Num() > 0)
	{
		if (!Single.IsEmpty())
		{
			OutError = TEXT("pass either property/value or properties, not both");
			return false;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Multiple->Values)
		{
			if (!Pair.Value.IsValid() || Pair.Value->Type == EJson::Null
				|| Pair.Value->Type == EJson::Object || Pair.Value->Type == EJson::Array)
			{
				OutError = FString::Printf(
					TEXT("properties['%s'] must be a string, number, or bool"), *Pair.Key);
				return false;
			}
			OutFilters.Emplace(Pair.Key, Pair.Value);
		}
		return true;
	}
	if (Single.IsEmpty())
	{
		OutError = TEXT("property or properties is required");
		return false;
	}
	const TSharedPtr<FJsonValue> Expected = Params.IsValid() ? Params->TryGetField(TEXT("value")) : nullptr;
	if (!Expected.IsValid() || Expected->Type == EJson::Null
		|| Expected->Type == EJson::Object || Expected->Type == EJson::Array)
	{
		OutError = TEXT("value must be a string, number, or bool");
		return false;
	}
	OutFilters.Emplace(Single, Expected);
	return true;
}

void FUnrealMCPUtils::SortActorsByLevelAndName(TArray<AActor*>& Actors)
{
	Actors.Sort([](const AActor& Left, const AActor& Right)
	{
		const ULevel* LeftLevel = Left.GetLevel();
		const ULevel* RightLevel = Right.GetLevel();
		const FString LeftPackage = LeftLevel && LeftLevel->GetOutermost() ? LeftLevel->GetOutermost()->GetName() : FString();
		const FString RightPackage = RightLevel && RightLevel->GetOutermost() ? RightLevel->GetOutermost()->GetName() : FString();
		const int32 LevelOrder = LeftPackage.Compare(RightPackage);
		if (LevelOrder != 0)
		{
			return LevelOrder < 0;
		}
		return Left.GetName().Compare(Right.GetName()) < 0;
	});
}

void FUnrealMCPUtils::CollectActors(
	UWorld* World,
	ULevel* RequestedLevel,
	UClass* FilterClass,
	const FString& NameFilter,
	const FString& LabelFilter,
	const FString& TagFilter,
	int32 MaxActors,
	double DeadlineSeconds,
	TArray<AActor*>& OutActors,
	int32& OutScanned,
	FString& OutStoppedReason)
{
	OutActors.Reset();
	OutScanned = 0;
	OutStoppedReason.Reset();
	if (!World)
	{
		return;
	}
	const int32 Max = FMath::Max(1, MaxActors);
	bool bFull = false;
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
			++OutScanned;
			if ((OutScanned & 0x3F) == 0)
			{
				if (ConsumeCancelRequest())
				{
					OutStoppedReason = TEXT("cancelled");
					SortActorsByLevelAndName(OutActors);
					return;
				}
				if (FPlatformTime::Seconds() > DeadlineSeconds)
				{
					OutStoppedReason = TEXT("time");
					SortActorsByLevelAndName(OutActors);
					return;
				}
			}
			if (FilterClass && !Actor->IsA(FilterClass))
			{
				continue;
			}
			if (!MatchesNameFilter(Actor->GetName(), NameFilter)
				|| !MatchesNameFilter(Actor->GetActorLabel(), LabelFilter))
			{
				continue;
			}
			if (!TagFilter.IsEmpty() && !Actor->Tags.Contains(FName(*TagFilter)))
			{
				continue;
			}
			if (bFull)
			{
				OutStoppedReason = TEXT("actors");
				SortActorsByLevelAndName(OutActors);
				return;
			}
			OutActors.Add(Actor);
			if (OutActors.Num() >= Max)
			{
				bFull = true;
			}
		}
	}
	SortActorsByLevelAndName(OutActors);
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::NotFoundDetails(
	const FString& Kind,
	const FString& Requested,
	const TArray<FString>& Candidates)
{
	TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
	Details->SetStringField(TEXT("kind"), Kind);
	Details->SetStringField(TEXT("requested"), Requested);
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

FUnrealMCPResult FUnrealMCPUtils::NotFoundError(
	const FString& Code,
	const FString& Kind,
	const FString& Requested,
	const FString& Message,
	const TArray<FString>& Candidates)
{
	return FUnrealMCPResult::Error(
		Code,
		Message,
		NotFoundDetails(Kind, Requested, SuggestNameMatches(Candidates, Requested, 5)));
}

TArray<FString> FUnrealMCPUtils::BlueprintGraphNames(const UBlueprint* Blueprint)
{
	TArray<FString> Names;
	if (!Blueprint)
	{
		return Names;
	}
	const auto AddGraphs = [&Names](const TArray<UEdGraph*>& Graphs)
	{
		for (const UEdGraph* Graph : Graphs)
		{
			if (Graph)
			{
				Names.AddUnique(Graph->GetName());
			}
		}
	};
	AddGraphs(Blueprint->UbergraphPages);
	AddGraphs(Blueprint->FunctionGraphs);
	AddGraphs(Blueprint->MacroGraphs);
	return Names;
}

UBlueprint* FUnrealMCPUtils::ResolveBlueprintObject(UObject* Object)
{
	if (UBlueprint* Blueprint = Cast<UBlueprint>(Object))
	{
		return Blueprint;
	}
	if (UBlueprintGeneratedClass* GeneratedClass = Cast<UBlueprintGeneratedClass>(Object))
	{
		return Cast<UBlueprint>(GeneratedClass->ClassGeneratedBy);
	}
	if (UClass* Class = Cast<UClass>(Object))
	{
		return UBlueprint::GetBlueprintFromClass(Class);
	}
	return nullptr;
}

bool FUnrealMCPUtils::ReadNumber(
	const TSharedPtr<FJsonObject>& Object,
	const TCHAR* Key,
	bool bRequired,
	bool& bPresent,
	double& OutValue,
	FString& OutError)
{
	bPresent = false;
	if (!Object.IsValid() || !Object->HasField(Key))
	{
		if (bRequired)
		{
			OutError = FString::Printf(TEXT("%s is required"), Key);
			return false;
		}
		return true;
	}

	bPresent = true;
	const TSharedPtr<FJsonValue> Field = Object->TryGetField(Key);
	if (!Field.IsValid() || Field->Type != EJson::Number)
	{
		OutError = FString::Printf(TEXT("%s must be a number"), Key);
		return false;
	}
	OutValue = Field->AsNumber();
	if (!FMath::IsFinite(OutValue))
	{
		OutError = FString::Printf(TEXT("%s must be finite"), Key);
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::DefaultsEqual(float A, float B)
{
	const bool bUnsetA = A == MAX_flt;
	const bool bUnsetB = B == MAX_flt;
	if (bUnsetA || bUnsetB)
	{
		return bUnsetA == bUnsetB;
	}
	return FMath::IsNearlyEqual(A, B);
}

const TCHAR* FUnrealMCPUtils::CompileSeverityName(EMessageSeverity::Type Severity)
{
	switch (Severity)
	{
	case EMessageSeverity::CriticalError:
		return TEXT("critical_error");
	case EMessageSeverity::Error:
		return TEXT("error");
	case EMessageSeverity::PerformanceWarning:
		return TEXT("performance_warning");
	case EMessageSeverity::Warning:
		return TEXT("warning");
	case EMessageSeverity::Info:
	default:
		return TEXT("info");
	}
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::CompileBlueprint(UBlueprint* Blueprint)
{
	FCompilerResultsLog ResultsLog;
	FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipSave, &ResultsLog);

	TArray<TSharedPtr<FJsonValue>> Messages;
	for (const TSharedRef<FTokenizedMessage>& Message : ResultsLog.Messages)
	{
		TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
		const EMessageSeverity::Type Severity = Message->GetSeverity();
		Item->SetStringField(TEXT("severity"), FUnrealMCPUtils::CompileSeverityName(Severity));
		Item->SetNumberField(TEXT("severity_value"), static_cast<int32>(Severity));
		Item->SetStringField(TEXT("message"), Message->ToText().ToString());
		const FName Identifier = Message->GetIdentifier();
		if (!Identifier.IsNone())
		{
			Item->SetStringField(TEXT("identifier"), Identifier.ToString());
		}

		TArray<TSharedPtr<FJsonValue>> NodeRows;
		TSet<FString> SeenGuids;
		for (const TSharedRef<IMessageToken>& Token : Message->GetMessageTokens())
		{
			if (Token->GetType() != EMessageToken::Object)
			{
				continue;
			}
			const TSharedRef<FUObjectToken> ObjectToken = StaticCastSharedRef<FUObjectToken>(Token);
			const UEdGraphNode* Node = Cast<UEdGraphNode>(ObjectToken->GetObject().Get());
			if (!Node || !Node->NodeGuid.IsValid())
			{
				continue;
			}
			const FString Guid = Node->NodeGuid.ToString();
			if (SeenGuids.Contains(Guid))
			{
				continue;
			}
			SeenGuids.Add(Guid);

			TSharedPtr<FJsonObject> NodeJson = MakeShared<FJsonObject>();
			NodeJson->SetStringField(TEXT("guid"), Guid);
			NodeJson->SetStringField(TEXT("class"), Node->GetClass() ? Node->GetClass()->GetName() : FString());
			if (const UEdGraph* Graph = Node->GetGraph())
			{
				NodeJson->SetStringField(TEXT("graph"), Graph->GetName());
			}
			NodeJson->SetStringField(TEXT("title"), Node->GetNodeTitle(ENodeTitleType::ListView).ToString());
			NodeRows.Add(MakeShareable(new FJsonValueObject(NodeJson)));
		}
		if (NodeRows.Num() > 0)
		{
			Item->SetArrayField(TEXT("nodes"), NodeRows);
		}
		Messages.Add(MakeShareable(new FJsonValueObject(Item)));
	}

	TSharedPtr<FJsonObject> Compile = MakeShared<FJsonObject>();
	Compile->SetBoolField(TEXT("success"), ResultsLog.NumErrors == 0);
	Compile->SetNumberField(TEXT("errors"), ResultsLog.NumErrors);
	Compile->SetNumberField(TEXT("warnings"), ResultsLog.NumWarnings);
	Compile->SetArrayField(TEXT("messages"), Messages);
	return Compile;
}

FString FUnrealMCPUtils::BlueprintTypeToString(EBlueprintType Type)
{
	switch (Type)
	{
	case BPTYPE_Const:
		return TEXT("const");
	case BPTYPE_MacroLibrary:
		return TEXT("macro_library");
	case BPTYPE_Interface:
		return TEXT("interface");
	case BPTYPE_LevelScript:
		return TEXT("level_script");
	case BPTYPE_FunctionLibrary:
		return TEXT("function_library");
	case BPTYPE_Normal:
	default:
		return TEXT("normal");
	}
}

FString FUnrealMCPUtils::BlendOptionToString(EAlphaBlendOption Option)
{
	switch (Option)
	{
	case EAlphaBlendOption::Cubic:
		return TEXT("cubic");
	case EAlphaBlendOption::HermiteCubic:
		return TEXT("hermite_cubic");
	case EAlphaBlendOption::Sinusoidal:
		return TEXT("sinusoidal");
	case EAlphaBlendOption::QuadraticInOut:
		return TEXT("quadratic_in_out");
	case EAlphaBlendOption::CubicInOut:
		return TEXT("cubic_in_out");
	case EAlphaBlendOption::QuarticInOut:
		return TEXT("quartic_in_out");
	case EAlphaBlendOption::QuinticInOut:
		return TEXT("quintic_in_out");
	case EAlphaBlendOption::CircularIn:
		return TEXT("circular_in");
	case EAlphaBlendOption::CircularOut:
		return TEXT("circular_out");
	case EAlphaBlendOption::CircularInOut:
		return TEXT("circular_in_out");
	case EAlphaBlendOption::ExpIn:
		return TEXT("exp_in");
	case EAlphaBlendOption::ExpOut:
		return TEXT("exp_out");
	case EAlphaBlendOption::ExpInOut:
		return TEXT("exp_in_out");
	case EAlphaBlendOption::Custom:
		return TEXT("custom");
	case EAlphaBlendOption::Linear:
	default:
		return TEXT("linear");
	}
}

bool FUnrealMCPUtils::ParseBlendOption(const FString& Text, EAlphaBlendOption& OutOption, FString& OutError)
{
	const FString Key = Text.ToLower();
	if (Key == TEXT("linear")) OutOption = EAlphaBlendOption::Linear;
	else if (Key == TEXT("cubic")) OutOption = EAlphaBlendOption::Cubic;
	else if (Key == TEXT("hermite_cubic")) OutOption = EAlphaBlendOption::HermiteCubic;
	else if (Key == TEXT("sinusoidal")) OutOption = EAlphaBlendOption::Sinusoidal;
	else if (Key == TEXT("quadratic_in_out")) OutOption = EAlphaBlendOption::QuadraticInOut;
	else if (Key == TEXT("cubic_in_out")) OutOption = EAlphaBlendOption::CubicInOut;
	else if (Key == TEXT("quartic_in_out")) OutOption = EAlphaBlendOption::QuarticInOut;
	else if (Key == TEXT("quintic_in_out")) OutOption = EAlphaBlendOption::QuinticInOut;
	else if (Key == TEXT("circular_in")) OutOption = EAlphaBlendOption::CircularIn;
	else if (Key == TEXT("circular_out")) OutOption = EAlphaBlendOption::CircularOut;
	else if (Key == TEXT("circular_in_out")) OutOption = EAlphaBlendOption::CircularInOut;
	else if (Key == TEXT("exp_in")) OutOption = EAlphaBlendOption::ExpIn;
	else if (Key == TEXT("exp_out")) OutOption = EAlphaBlendOption::ExpOut;
	else if (Key == TEXT("exp_in_out")) OutOption = EAlphaBlendOption::ExpInOut;
	else if (Key == TEXT("custom")) OutOption = EAlphaBlendOption::Custom;
	else
	{
		OutError = FString::Printf(TEXT("Unknown blend option '%s'"), *Text);
		return false;
	}
	return true;
}

TArray<FString> FUnrealMCPUtils::ClassNameCandidates()
{
	static TArray<FString> Cached;
	static double CachedAt = -1000.0;
	const double Now = FPlatformTime::Seconds();
	if (Now - CachedAt <= 10.0 && Cached.Num() > 0)
	{
		return Cached;
	}

	TArray<FString> Candidates;
	for (TObjectIterator<UClass> It; It; ++It)
	{
		const UClass* Class = *It;
		if (!Class || Class->HasAnyClassFlags(CLASS_Deprecated))
		{
			continue;
		}
		if (Class == UClass::StaticClass() || Class == UFunction::StaticClass() || Class == UPackage::StaticClass())
		{
			continue;
		}
		const FString Name = Class->GetName();
		if (Name.StartsWith(TEXT("SKEL_")) || Name.StartsWith(TEXT("REINST_")) || Name.StartsWith(TEXT("TRASH_")))
		{
			continue;
		}
		Candidates.AddUnique(Name);
		Candidates.AddUnique(Class->GetPathName());
	}
	Cached = MoveTemp(Candidates);
	CachedAt = Now;
	return Cached;
}

FUnrealMCPResult FUnrealMCPUtils::ClassNotFoundError(
	const FString& InName,
	const FString& Message,
	const TArray<FString>* ExtraCandidates)
{
	TArray<FString> Candidates = ClassNameCandidates();
	if (ExtraCandidates)
	{
		for (const FString& Candidate : *ExtraCandidates)
		{
			Candidates.AddUnique(Candidate);
		}
	}
	const TArray<FString> Matches = SuggestNameMatches(Candidates, InName, 5);
	FString Text = Message.IsEmpty() ? FString::Printf(TEXT("Class '%s' was not found"), *InName) : Message;
	if (Matches.Num() > 0 && !Text.Contains(TEXT("Did you mean")))
	{
		Text += FString::Printf(TEXT(" Did you mean: %s?"), *FString::Join(Matches, TEXT(", ")));
	}
	return FUnrealMCPResult::Error(TEXT("ClassNotFound"), Text, NotFoundDetails(TEXT("class"), InName, Matches));
}

FUnrealMCPResult FUnrealMCPUtils::ClassNotFoundErrorForCandidates(
	const FString& InName,
	const FString& Message,
	const TArray<FString>& Candidates)
{
	const TArray<FString> Matches = SuggestNameMatches(Candidates, InName, 5);
	FString Text = Message.IsEmpty()
		? FString::Printf(TEXT("Class '%s' was not found"), *InName)
		: Message;
	if (Matches.Num() > 0 && !Text.Contains(TEXT("Did you mean")))
	{
		Text += FString::Printf(TEXT(" Did you mean: %s?"), *FString::Join(Matches, TEXT(", ")));
	}
	return FUnrealMCPResult::Error(
		TEXT("ClassNotFound"), Text, NotFoundDetails(TEXT("class"), InName, Matches));
}

UClass* FUnrealMCPUtils::ResolveClass(const FString& InName, FString& OutError)
{
	if (InName.IsEmpty())
	{
		OutError = TEXT("Class name is empty");
		return nullptr;
	}

	if (UClass* Class = Cast<UClass>(_Utils::FindTypeByName(UClass::StaticClass(), InName)))
	{
		return Class;
	}

	const FString GeneratedName = InName.EndsWith(TEXT("_C")) ? InName : InName + TEXT("_C");
	if (UClass* Class = Cast<UClass>(_Utils::FindTypeByName(UClass::StaticClass(), GeneratedName)))
	{
		return Class;
	}

	if (UBlueprint* Blueprint = Cast<UBlueprint>(_Utils::FindTypeByName(UBlueprint::StaticClass(), InName)))
	{
		if (Blueprint->GeneratedClass)
		{
			return Blueprint->GeneratedClass;
		}
	}

	OutError = FString::Printf(TEXT("Class not found: %s"), *InName);
	OutError += SuggestNames(ClassNameCandidates(), InName, 5);
	return nullptr;
}

UScriptStruct* FUnrealMCPUtils::ResolveStruct(const FString& InName, FString& OutError)
{
	if (InName.IsEmpty())
	{
		OutError = TEXT("Struct name is empty");
		return nullptr;
	}

	if (UScriptStruct* Struct = Cast<UScriptStruct>(_Utils::FindTypeByName(UScriptStruct::StaticClass(), InName)))
	{
		return Struct;
	}

	FString WithF = InName;
	if (!WithF.StartsWith(TEXT("F")) && !WithF.Contains(TEXT(".")))
	{
		WithF = TEXT("F") + InName;
		if (UScriptStruct* Struct = Cast<UScriptStruct>(_Utils::FindTypeByName(UScriptStruct::StaticClass(), WithF)))
		{
			return Struct;
		}
	}

	OutError = FString::Printf(TEXT("Struct not found: %s"), *InName);
	return nullptr;
}

UEnum* FUnrealMCPUtils::ResolveEnum(const FString& InName, FString& OutError)
{
	if (InName.IsEmpty())
	{
		OutError = TEXT("Enum name is empty");
		return nullptr;
	}

	if (UEnum* Enum = Cast<UEnum>(_Utils::FindTypeByName(UEnum::StaticClass(), InName)))
	{
		return Enum;
	}

	OutError = FString::Printf(TEXT("Enum not found: %s"), *InName);
	return nullptr;
}

FString FUnrealMCPUtils::SlotNameString(const FName& Name)
{
	return Name.IsNone() ? FString() : Name.ToString();
}

FString FUnrealMCPUtils::EnumeratorShortName(const FString& FullName)
{
	int32 ColonIndex = INDEX_NONE;
	if (FullName.FindLastChar(TEXT(':'), ColonIndex))
	{
		return FullName.Mid(ColonIndex + 1);
	}
	return FullName;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::MaterialSlotToJson(int32 Index, const FName& SlotName, const UObject* Material)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("index"), Index);
	Json->SetStringField(TEXT("slot"), SlotNameString(SlotName));
	Json->SetStringField(TEXT("material"), AssetPathOrEmpty(Material));
	return Json;
}

bool FUnrealMCPUtils::ResolveMaterialSlot(
	const TArray<FName>& SlotNames,
	const TSharedPtr<FJsonObject>& Params,
	int32& OutIndex,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>* OutDetails)
{
	TArray<FString> SlotNameStrings;
	SlotNameStrings.Reserve(SlotNames.Num());
	for (const FName& SlotName : SlotNames)
	{
		SlotNameStrings.Add(SlotName.ToString());
	}

	auto SetSlotNotFound = [&](
		const FString& Message,
		const FString& Requested,
		const TArray<FString>& Candidates,
		bool bIndexRequest)
	{
		OutCode = TEXT("SlotNotFound");
		OutError = Message;
		if (!OutDetails)
		{
			return;
		}
		TSharedPtr<FJsonObject> Details = NotFoundDetails(TEXT("slot"), Requested, Candidates);
		Details->SetNumberField(TEXT("slot_count"), SlotNames.Num());
		if (bIndexRequest)
		{
			Details->SetStringField(TEXT("requested_index"), Requested);
		}
		*OutDetails = Details;
	};

	bool bHasIndex = false;
	int32 Index = INDEX_NONE;
	if (!TryReadPresentInt(Params, TEXT("index"), bHasIndex, Index, OutError))
	{
		OutCode = TEXT("InvalidRequest");
		return false;
	}

	const bool bHasSlotField = Params.IsValid() && Params->HasField(TEXT("slot"));
	const FString Slot = GetStringParam(Params, TEXT("slot"));
	const bool bHasSlot = bHasSlotField && !Slot.IsEmpty();
	if (!bHasIndex && !bHasSlot)
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("index or slot is required");
		return false;
	}

	if (bHasSlot)
	{
		const FName SlotName(*Slot);
		TArray<int32> Matches;
		for (int32 MaterialIndex = 0; MaterialIndex < SlotNames.Num(); ++MaterialIndex)
		{
			if (SlotNames[MaterialIndex] == SlotName)
			{
				Matches.Add(MaterialIndex);
			}
		}
		if (Matches.Num() == 0)
		{
			SetSlotNotFound(
				FString::Printf(TEXT("Material slot '%s' was not found"), *Slot) + SuggestNames(SlotNameStrings, Slot),
				Slot,
				SuggestNameMatches(SlotNameStrings, Slot, 5),
				false);
			return false;
		}
		if (!bHasIndex && Matches.Num() > 1)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Material slot '%s' is used more than once; pass index"), *Slot);
			return false;
		}
		if (!bHasIndex)
		{
			Index = Matches[0];
		}
	}

	if (!SlotNames.IsValidIndex(Index))
	{
		TArray<FString> Indices;
		for (int32 SlotIndex = 0; SlotIndex < SlotNames.Num(); ++SlotIndex)
		{
			Indices.Add(FString::FromInt(SlotIndex));
		}
		SetSlotNotFound(
			FString::Printf(TEXT("Material slot index %d was not found"), Index),
			FString::FromInt(Index),
			Indices,
			true);
		return false;
	}
	if (bHasSlot && SlotNames[Index] != FName(*Slot))
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("index and slot do not refer to the same material slot");
		return false;
	}

	OutIndex = Index;
	return true;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::NamedTransformToJson(
	const FString& Name,
	const FVector& Location,
	const FRotator& Rotation,
	const FVector& Scale,
	int32 Index)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	if (Index != INDEX_NONE)
	{
		Json->SetNumberField(TEXT("index"), Index);
	}
	Json->SetStringField(TEXT("name"), Name);
	Json->SetObjectField(TEXT("location"), VectorToJson(Location));
	Json->SetObjectField(TEXT("rotation"), RotatorToJson(Rotation));
	Json->SetObjectField(TEXT("scale"), VectorToJson(Scale));
	return Json;
}

bool FUnrealMCPUtils::ResolveJsonValues(
	const TSharedPtr<FJsonObject>& Object,
	const TCHAR* SingleNameKey,
	bool bRequired,
	TSharedPtr<FJsonObject>& OutValues,
	FString& OutError)
{
	OutValues.Reset();
	const FString Requirement = FString::Printf(TEXT("values object, or %s+value, is required"), SingleNameKey ? SingleNameKey : TEXT("field"));
	if (!Object.IsValid())
	{
		OutError = Requirement;
		return false;
	}

	const bool bHasValues = Object->HasField(TEXT("values"));
	const FString SingleName = GetStringParam(Object, SingleNameKey ? SingleNameKey : TEXT("field"));
	const bool bHasSingle = !SingleName.IsEmpty() || Object->HasField(TEXT("value"));
	if (!bHasValues && !bHasSingle)
	{
		if (bRequired)
		{
			OutError = Requirement;
			return false;
		}
		return true;
	}

	if (bHasValues)
	{
		OutValues = GetObjectParam(Object, TEXT("values"));
		if (!OutValues.IsValid())
		{
			OutError = TEXT("values must be an object");
			return false;
		}
		if (OutValues->Values.Num() == 0)
		{
			OutError = TEXT("values must not be empty");
			return false;
		}
		return true;
	}

	if (SingleName.IsEmpty() || !Object->HasField(TEXT("value")))
	{
		OutError = Requirement;
		return false;
	}

	const TSharedPtr<FJsonValue> Value = Object->Values.FindRef(TEXT("value"));
	if (!Value.IsValid() || Value->IsNull())
	{
		OutError = TEXT("value must not be null");
		return false;
	}

	OutValues = MakeShared<FJsonObject>();
	OutValues->SetField(SingleName, Value);
	return true;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::VectorToJson(const FVector& Value)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("x"), Value.X);
	Json->SetNumberField(TEXT("y"), Value.Y);
	Json->SetNumberField(TEXT("z"), Value.Z);
	return Json;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::Vector2ToJson(const FVector2D& Value)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("x"), Value.X);
	Json->SetNumberField(TEXT("y"), Value.Y);
	return Json;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::MarginToJson(const FMargin& Value)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("left"), Value.Left);
	Json->SetNumberField(TEXT("top"), Value.Top);
	Json->SetNumberField(TEXT("right"), Value.Right);
	Json->SetNumberField(TEXT("bottom"), Value.Bottom);
	return Json;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::ColorToJson(const FLinearColor& Value)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("r"), Value.R);
	Json->SetNumberField(TEXT("g"), Value.G);
	Json->SetNumberField(TEXT("b"), Value.B);
	Json->SetNumberField(TEXT("a"), Value.A);
	return Json;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::RotatorToJson(const FRotator& Value)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("pitch"), Value.Pitch);
	Json->SetNumberField(TEXT("yaw"), Value.Yaw);
	Json->SetNumberField(TEXT("roll"), Value.Roll);
	return Json;
}

namespace _Utils
{
bool ReadOptionalNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, double& InOut){
		if (!Object.IsValid() || !Object->HasField(Key))
		{
			return true;
		}
		double Number = 0.0;
		if (!Object->TryGetNumberField(Key, Number) || !FMath::IsFinite(Number))
		{
			return false;
		}
		InOut = Number;
		return true;
	}
}

bool FUnrealMCPUtils::ReadPartialVector(const TSharedPtr<FJsonObject>& Params, const FString& Key, FVector& InOut, bool& bPresent, FString& OutError)
{
	bPresent = false;
	if (!Params.IsValid() || !Params->HasField(Key))
	{
		return true;
	}
	const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
	if (!Params->TryGetObjectField(Key, ObjectPtr) || !ObjectPtr || !(*ObjectPtr).IsValid())
	{
		OutError = FString::Printf(TEXT("%s must be an object with x, y, z"), *Key);
		return false;
	}
	const TSharedPtr<FJsonObject> Components = *ObjectPtr;
	double X = InOut.X;
	double Y = InOut.Y;
	double Z = InOut.Z;
	if (!_Utils::ReadOptionalNumber(Components, TEXT("x"), X) || !_Utils::ReadOptionalNumber(Components, TEXT("y"), Y) || !_Utils::ReadOptionalNumber(Components, TEXT("z"), Z))
	{
		OutError = FString::Printf(TEXT("%s components must be numbers"), *Key);
		return false;
	}

	TArray<FString> Allowed;
	Allowed.Add(TEXT("x"));
	Allowed.Add(TEXT("y"));
	Allowed.Add(TEXT("z"));
	TArray<FString> Unknown;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Components->Values)
	{
		if (!Allowed.Contains(Pair.Key))
		{
			Unknown.Add(Pair.Key);
		}
	}
	if (Unknown.Num() > 0)
	{
		OutError = FString::Printf(
			TEXT("%s has unknown component(s) '%s'; allowed components are %s"),
			*Key,
			*FString::Join(Unknown, TEXT("', '")),
			*FString::Join(Allowed, TEXT(", ")));
		return false;
	}

	InOut = FVector(X, Y, Z);
	bPresent = true;
	return true;
}

bool FUnrealMCPUtils::ReadPartialRotator(const TSharedPtr<FJsonObject>& Params, const FString& Key, FRotator& InOut, bool& bPresent, FString& OutError)
{
	bPresent = false;
	if (!Params.IsValid() || !Params->HasField(Key))
	{
		return true;
	}
	const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
	if (!Params->TryGetObjectField(Key, ObjectPtr) || !ObjectPtr || !(*ObjectPtr).IsValid())
	{
		OutError = FString::Printf(TEXT("%s must be an object with pitch, yaw, roll"), *Key);
		return false;
	}
	const TSharedPtr<FJsonObject> Components = *ObjectPtr;
	double Pitch = InOut.Pitch;
	double Yaw = InOut.Yaw;
	double Roll = InOut.Roll;
	if (!_Utils::ReadOptionalNumber(Components, TEXT("pitch"), Pitch) || !_Utils::ReadOptionalNumber(Components, TEXT("yaw"), Yaw) || !_Utils::ReadOptionalNumber(Components, TEXT("roll"), Roll))
	{
		OutError = FString::Printf(TEXT("%s components must be numbers"), *Key);
		return false;
	}

	TArray<FString> Allowed;
	Allowed.Add(TEXT("pitch"));
	Allowed.Add(TEXT("yaw"));
	Allowed.Add(TEXT("roll"));
	TArray<FString> Unknown;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Components->Values)
	{
		if (!Allowed.Contains(Pair.Key))
		{
			Unknown.Add(Pair.Key);
		}
	}
	if (Unknown.Num() > 0)
	{
		OutError = FString::Printf(
			TEXT("%s has unknown component(s) '%s'; allowed components are %s"),
			*Key,
			*FString::Join(Unknown, TEXT("', '")),
			*FString::Join(Allowed, TEXT(", ")));
		return false;
	}

	InOut = FRotator(Pitch, Yaw, Roll);
	bPresent = true;
	return true;
}

bool FUnrealMCPUtils::ApplySkeletalSocketFields(
	USkeletalMeshSocket* Socket,
	const USkeleton* BoneSkeleton,
	const FReferenceSkeleton* BoneRefSkeleton,
	const TSharedPtr<FJsonObject>& Params,
	bool bCreating,
	FString& OutError,
	FString* OutCode)
{
	auto Fail = [OutCode, &OutError](const TCHAR* Code, const FString& Message)
	{
		if (OutCode)
		{
			*OutCode = Code;
		}
		OutError = Message;
		return false;
	};
	if (!Socket)
	{
		return Fail(TEXT("InvalidRequest"), TEXT("Socket is missing"));
	}

	FVector Location = bCreating ? FVector::ZeroVector : Socket->RelativeLocation;
	FRotator Rotation = bCreating ? FRotator::ZeroRotator : Socket->RelativeRotation;
	FVector Scale = bCreating ? FVector::OneVector : Socket->RelativeScale;
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	if (!ReadPartialVector(Params, TEXT("location"), Location, bLocation, OutError)
		|| !ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, OutError)
		|| !ReadPartialVector(Params, TEXT("scale"), Scale, bScale, OutError))
	{
		return Fail(TEXT("InvalidRequest"), OutError);
	}

	if (Params.IsValid() && Params->HasField(TEXT("bone")))
	{
		const FString BoneName = GetStringParam(Params, TEXT("bone"));
		if (BoneName.IsEmpty() || !BoneRefSkeleton || BoneRefSkeleton->FindBoneIndex(*BoneName) == INDEX_NONE)
		{
			return Fail(
				TEXT("BoneNotFound"),
				FString::Printf(TEXT("Bone '%s' was not found"), *BoneName)
					+ SuggestBoneNames(BoneSkeleton, BoneName));
		}
		Socket->BoneName = *BoneName;
	}
	else if (bCreating)
	{
		return Fail(TEXT("InvalidRequest"), TEXT("bone is required"));
	}

	if (bLocation || bCreating)
	{
		Socket->RelativeLocation = Location;
	}
	if (bRotation || bCreating)
	{
		Socket->RelativeRotation = Rotation;
	}
	if (bScale || bCreating)
	{
		Socket->RelativeScale = Scale;
	}

	if (BoneSkeleton && Socket->BoneName.IsNone())
	{
		return Fail(TEXT("InvalidRequest"), TEXT("bone is required"));
	}
	return true;
}

namespace _Utils
{
bool FieldNameMatchesProperty(const FProperty* Property, const FString& FieldName){
		const FString Name = Property->GetName();
		if (Name == FieldName)
		{
			return true;
		}
		const FString Authored = Property->GetAuthoredName();
		if (!Authored.IsEmpty() && Authored == FieldName)
		{
			return true;
		}
		if (!Name.IsEmpty() && FJsonObjectConverter::StandardizeCase(Name) == FieldName)
		{
			return true;
		}
		return !Authored.IsEmpty() && FJsonObjectConverter::StandardizeCase(Authored) == FieldName;
	}

bool PropertyIsEditableData(const FProperty* Property){
		return Property
			&& Property->HasAnyPropertyFlags(CPF_Edit)
			&& !Property->HasAnyPropertyFlags(CPF_Transient | CPF_Deprecated);
	}

FProperty* FindStructFieldForJsonKey(const UStruct* Struct, const FString& FieldName, FString& OutError){
		FProperty* ExactName = nullptr;
		FProperty* AliasMatch = nullptr;
		for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			FProperty* Property = *It;
			if (Property->GetName() == FieldName)
			{
				ExactName = Property;
				break;
			}
			if (FieldNameMatchesProperty(Property, FieldName))
			{
				if (AliasMatch && AliasMatch != Property)
				{
					OutError = FString::Printf(
						TEXT("Field '%s' is ambiguous between '%s' and '%s'"),
						*FieldName,
						*AliasMatch->GetName(),
						*Property->GetName());
					return nullptr;
				}
				AliasMatch = Property;
			}
		}
		if (ExactName)
		{
			return ExactName;
		}
		if (AliasMatch)
		{
			return AliasMatch;
		}
		OutError = FString::Printf(TEXT("Field '%s' not found"), *FieldName);
		TArray<FString> Candidates;
		for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			Candidates.Add((*It)->GetName());
		}
		OutError += FUnrealMCPUtils::SuggestNames(Candidates, FieldName);
		return nullptr;
	}

UClass* ResolveClassAssetPath(const FString& Text)
{
	if (!Text.StartsWith(TEXT("/")))
	{
		return nullptr;
	}
	if (UClass* NativeClass = LoadObject<UClass>(nullptr, *Text))
	{
		return NativeClass;
	}
	UObject* Asset = LoadObject<UObject>(nullptr, *Text);
	if (UBlueprint* Blueprint = Cast<UBlueprint>(Asset))
	{
		return Blueprint->GeneratedClass;
	}
	return nullptr;
}

bool ApplyJsonFieldsToMemory(
		const TSharedPtr<FJsonObject>& Json,
		const UStruct* Struct,
		void* Data,
		bool bRequireEditable,
		FString& OutError,
		TArray<FProperty*>* OutAppliedProperties,
		UObject* ImportOwner){
		if (!Json.IsValid() || !Struct || !Data)
		{
			OutError = TEXT("Invalid JSON or struct");
			return false;
		}
		if (Json->Values.Num() == 0)
		{
			OutError = TEXT("values must not be empty");
			return false;
		}

		TSet<FProperty*> SeenProperties;
		for (const auto& Pair : Json->Values)
		{
			if (Pair.Key.IsEmpty())
			{
				OutError = TEXT("Field name must not be empty");
				return false;
			}
			if (!Pair.Value.IsValid())
			{
				OutError = FString::Printf(TEXT("Field '%s' value must not be null"), *Pair.Key);
				return false;
			}

			FProperty* Property = FindStructFieldForJsonKey(Struct, Pair.Key, OutError);
			if (!Property)
			{
				return false;
			}
			if (bRequireEditable && (!PropertyIsEditableData(Property) || Property->HasAnyPropertyFlags(CPF_EditConst)))
			{
				OutError = FString::Printf(TEXT("Property '%s' is not editable"), *Pair.Key);
				return false;
			}
			if (SeenProperties.Contains(Property))
			{
				OutError = FString::Printf(TEXT("Duplicate field '%s' maps to '%s'"), *Pair.Key, *Property->GetName());
				return false;
			}
			SeenProperties.Add(Property);

			void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Data);
			if (Pair.Value->IsNull())
			{
				const bool bContainer = Property->IsA<FArrayProperty>() || Property->IsA<FSetProperty>() || Property->IsA<FMapProperty>();
				const bool bReference = Property->IsA<FObjectPropertyBase>() || Property->IsA<FInterfaceProperty>();
				if (bContainer)
				{
					if (FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
					{
						FScriptArrayHelper Helper(ArrayProperty, ValuePtr);
						Helper.EmptyValues();
					}
					else if (FSetProperty* SetProperty = CastField<FSetProperty>(Property))
					{
						FScriptSetHelper Helper(SetProperty, ValuePtr);
						Helper.EmptyElements();
					}
					else if (FMapProperty* MapProperty = CastField<FMapProperty>(Property))
					{
						FScriptMapHelper Helper(MapProperty, ValuePtr);
						Helper.EmptyValues();
					}
				}
				else if (!bReference)
				{
					OutError = FString::Printf(TEXT("Field '%s' cannot be null"), *Pair.Key);
					return false;
				}
				else
				{
					FString ImportError;
					if (!FUnrealMCPUtils::ImportPropertyValue(Property, Data, ImportOwner, TEXT("None"), ImportError))
					{
						OutError = FString::Printf(TEXT("Field '%s' cannot be null"), *Pair.Key);
						return false;
					}
				}
			}
			else
			{
				if (FTextProperty* TextProperty = CastField<FTextProperty>(Property))
				{
					if (Pair.Value->Type == EJson::String)
					{
						const FString TextValue = Pair.Value->AsString();
						const bool bLocalizedLiteral =
							TextValue.StartsWith(TEXT("NSLOCTEXT("), ESearchCase::IgnoreCase)
							|| TextValue.StartsWith(TEXT("LOCTABLE("), ESearchCase::IgnoreCase)
							|| TextValue.StartsWith(TEXT("INVTEXT("), ESearchCase::IgnoreCase);
						if (bLocalizedLiteral)
						{
							FString ImportError;
							if (!FUnrealMCPUtils::ImportPropertyValue(
									Property, Data, ImportOwner, TextValue, ImportError))
							{
								OutError = FString::Printf(
									TEXT("Field '%s' is not a valid FText literal: %s"),
									*Pair.Key,
									*ImportError);
								return false;
							}
							const FText Imported =
								TextProperty->GetPropertyValue(ValuePtr);
							FName TableId;
							FString TableKey;
							if (FTextInspector::GetTableIdAndKey(
									Imported, TableId, TableKey))
							{
								const UStringTable* Table = LoadObject<UStringTable>(
									nullptr, *TableId.ToString());
								FString SourceString;
								if (!Table
									|| !Table->GetStringTable()->GetSourceString(
										TableKey, SourceString))
								{
									OutError = FString::Printf(
										TEXT("Field '%s': string table '%s' has no key '%s'"),
										*Pair.Key,
										*TableId.ToString(),
										*TableKey);
									return false;
								}
							}
							if (OutAppliedProperties)
							{
								OutAppliedProperties->Add(Property);
							}
							continue;
						}
					}
				}
				if (FClassProperty* ClassProperty = CastField<FClassProperty>(Property))
				{
					if (Pair.Value->Type == EJson::String)
					{
						const FString ClassText = Pair.Value->AsString();
						if (ClassText.StartsWith(TEXT("/")))
						{
							UClass* Resolved = ResolveClassAssetPath(ClassText);
							if (!Resolved
								|| (ClassProperty->MetaClass
									&& !Resolved->IsChildOf(ClassProperty->MetaClass)))
							{
								OutError = FString::Printf(
									TEXT("Field '%s': '%s' does not resolve to a %s class or a Blueprint with a generated class"),
									*Pair.Key,
									*ClassText,
									ClassProperty->MetaClass
										? *ClassProperty->MetaClass->GetName()
										: TEXT("compatible"));
								return false;
							}
							ClassProperty->SetObjectPropertyValue(ValuePtr, Resolved);
							if (OutAppliedProperties)
							{
								OutAppliedProperties->Add(Property);
							}
							continue;
						}
					}
				}
				if (FSetProperty* SetProperty = CastField<FSetProperty>(Property))
				{
					FScriptSetHelper Helper(SetProperty, ValuePtr);
					Helper.EmptyElements();
				}
				if (!FJsonObjectConverter::JsonValueToUProperty(Pair.Value, Property, ValuePtr, 0, 0))
				{
					FString ImportError;
					if (Pair.Value->Type != EJson::String
						|| !FUnrealMCPUtils::ImportPropertyValue(Property, Data, ImportOwner, Pair.Value->AsString(), ImportError))
					{
						OutError = FString::Printf(TEXT("Failed to set field '%s'"), *Pair.Key);
						return false;
					}
				}
			}
			if (OutAppliedProperties)
			{
				OutAppliedProperties->Add(Property);
			}
		}
		return true;
	}
}

FString FUnrealMCPUtils::MakeErrorJson(const FString& Id, const FString& Code, const FString& Message, const TSharedPtr<FJsonObject>& Details)
{
	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("id"), Id);
	Root->SetBoolField(TEXT("ok"), false);
	TSharedPtr<FJsonObject> Error = MakeShared<FJsonObject>();
	Error->SetStringField(TEXT("code"), Code);
	Error->SetStringField(TEXT("message"), Message);
	if (Details.IsValid())
	{
		Error->SetObjectField(TEXT("details"), Details);
	}
	Root->SetObjectField(TEXT("error"), Error);
	return JsonToString(Root);
}

FString FUnrealMCPUtils::MakeOkJson(const FString& Id, const TSharedPtr<FJsonObject>& Result)
{
	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("id"), Id);
	Root->SetBoolField(TEXT("ok"), true);
	Root->SetObjectField(TEXT("result"), Result.IsValid() ? Result : MakeShared<FJsonObject>());
	return JsonToString(Root);
}

namespace _Utils
{
FUnrealMCPWidgetLookup WidgetLookup_NotFound(const FString& Name, UWidgetBlueprint* Context){
		FUnrealMCPWidgetLookup Lookup;
		Lookup.Code = TEXT("WidgetNotFound");
		Lookup.Message = FString::Printf(TEXT("Widget '%s' was not found in this WidgetTree"), *Name);
		if (Context)
		{
			const TArray<FString> Names = FUnrealMCPUtils::WidgetTreeNames(Context);
			const TArray<FString> Matches = FUnrealMCPUtils::SuggestNameMatches(Names, Name);
			Lookup.Message += FUnrealMCPUtils::SuggestNames(Names, Name);
			Lookup.Details = FUnrealMCPUtils::NotFoundDetails(TEXT("widget"), Name, Matches);
		}
		return Lookup;
	}

FUnrealMCPWidgetLookup WidgetLookup_Resolve(UWidgetBlueprint* WidgetBlueprint, const FString& Name){
		if (!WidgetBlueprint || Name.IsEmpty())
		{
			return WidgetLookup_NotFound(Name, WidgetBlueprint);
		}

		bool bInherited = false;
		UWidgetBlueprint* ReadBlueprint = WidgetBlueprint;
		if (!FUnrealMCPUtils::WidgetBlueprintHasSourceWidgets(WidgetBlueprint))
		{
			UWidgetBlueprint* Owner = FUnrealMCPUtils::FindOwningWidgetTree(WidgetBlueprint, bInherited);
			if (bInherited && Owner)
			{
				ReadBlueprint = Owner;
			}
		}
		if (!ReadBlueprint)
		{
			return WidgetLookup_NotFound(Name, WidgetBlueprint);
		}

		TArray<FString> Parts;
		Name.ParseIntoArray(Parts, TEXT("/"), true);
		if (Parts.Num() == 0)
		{
			return WidgetLookup_NotFound(Name, ReadBlueprint);
		}

		UWidgetBlueprint* CurrentBlueprint = ReadBlueprint;
		UWidget* Current = nullptr;
		TSet<FString> Visited;
		Visited.Add(ReadBlueprint->GetPathName());
		for (int32 Index = 0; Index < Parts.Num(); ++Index)
		{
			if (Index > 0)
			{
				UWidgetBlueprint* Nested = FUnrealMCPUtils::GetUserWidgetBlueprint(Current);
				if (!Nested)
				{
					return WidgetLookup_NotFound(Name, CurrentBlueprint);
				}
				if (Visited.Contains(Nested->GetPathName()))
				{
					FUnrealMCPWidgetLookup Lookup;
					Lookup.Owner = Nested;
					Lookup.Code = TEXT("CircularReference");
					Lookup.Message = FString::Printf(TEXT("Widget path '%s' cycles through %s"), *Name, *Nested->GetPathName());
					return Lookup;
				}
				Visited.Add(Nested->GetPathName());
				CurrentBlueprint = Nested;
			}

			Current = FUnrealMCPUtils::FindWidgetInTree(CurrentBlueprint, Parts[Index]);
			if (!Current)
			{
				return WidgetLookup_NotFound(Name, CurrentBlueprint);
			}
		}

		FUnrealMCPWidgetLookup Lookup;
		Lookup.Widget = Current;
		Lookup.Owner = CurrentBlueprint;
		Lookup.bInherited = bInherited;
		Lookup.bNested = Parts.Num() > 1;
		Lookup.TreePath = Parts[0];
		for (int32 Index = 1; Index < Parts.Num(); ++Index)
		{
			Lookup.TreePath += TEXT("/") + Parts[Index];
		}
		return Lookup;
	}

bool Utils_IsCallableFunction(const UFunction* Function){
		return Function && !Function->HasAnyFunctionFlags(FUNC_Delegate | FUNC_UbergraphFunction);
	}

FString Utils_PropertyTypeName(const FProperty* Property){
		if (!Property)
		{
			return FString();
		}
		FString Extended;
		FString Type = Property->GetCPPType(&Extended);
		Type += Extended;
		return Type;
	}

TSharedPtr<FJsonObject> Utils_FunctionToJson(const UFunction* Function, const FUnrealMCPJsonFieldSet* Fields){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		if (!Fields || Fields->Matches(TEXT("name")))
		{
			Json->SetStringField(TEXT("name"), Function->GetName());
		}
		if (!Fields || Fields->Matches(TEXT("pure")))
		{
			Json->SetBoolField(TEXT("pure"), Function->HasAnyFunctionFlags(FUNC_BlueprintPure));
		}
		if (!Fields || Fields->Matches(TEXT("const")))
		{
			Json->SetBoolField(TEXT("const"), Function->HasAnyFunctionFlags(FUNC_Const));
		}
		if (!Fields || Fields->Matches(TEXT("call_in_editor")))
		{
			Json->SetBoolField(TEXT("call_in_editor"), Function->HasMetaData(TEXT("CallInEditor")));
		}

		if (Fields && !Fields->Matches(TEXT("parameters")))
		{
			return Json;
		}
		TArray<TSharedPtr<FJsonValue>> Parameters;
		for (TFieldIterator<FProperty> It(Function, EFieldIteratorFlags::ExcludeSuper); It; ++It)
		{
			FProperty* Property = *It;
			if (!Property->HasAnyPropertyFlags(CPF_Parm))
			{
				continue;
			}
			TSharedPtr<FJsonObject> Param = MakeShared<FJsonObject>();
			Param->SetStringField(TEXT("name"), Property->GetName());
			Param->SetStringField(TEXT("type"), Utils_PropertyTypeName(Property));
			Param->SetBoolField(TEXT("is_return"), Property->HasAnyPropertyFlags(CPF_ReturnParm));
			Param->SetBoolField(TEXT("is_out"), Property->HasAnyPropertyFlags(CPF_OutParm));
			Parameters.Add(MakeShareable(new FJsonValueObject(Param)));
		}
		Json->SetArrayField(TEXT("parameters"), Parameters);
		return Json;
	}

const TextureSettings_EnumEntry GCompression[] = {
		{TEXT("default"), TC_Default},
		{TEXT("normalmap"), TC_Normalmap},
		{TEXT("masks"), TC_Masks},
		{TEXT("grayscale"), TC_Grayscale},
		{TEXT("displacementmap"), TC_Displacementmap},
		{TEXT("vector_displacementmap"), TC_VectorDisplacementmap},
		{TEXT("hdr"), TC_HDR},
		{TEXT("editor_icon"), TC_EditorIcon},
		{TEXT("alpha"), TC_Alpha},
		{TEXT("distance_field_font"), TC_DistanceFieldFont},
		{TEXT("hdr_compressed"), TC_HDR_Compressed},
		{TEXT("bc7"), TC_BC7},
		{TEXT("half_float"), TC_HalfFloat},
		{TEXT("encoded_reflection_capture"), TC_EncodedReflectionCapture},
	};

const TextureSettings_EnumEntry GCompressionQuality[] = {
		{TEXT("default"), TCQ_Default},
		{TEXT("lowest"), TCQ_Lowest},
		{TEXT("low"), TCQ_Low},
		{TEXT("medium"), TCQ_Medium},
		{TEXT("high"), TCQ_High},
		{TEXT("highest"), TCQ_Highest},
	};

const TextureSettings_EnumEntry GFilter[] = {
		{TEXT("nearest"), TF_Nearest},
		{TEXT("bilinear"), TF_Bilinear},
		{TEXT("trilinear"), TF_Trilinear},
		{TEXT("default"), TF_Default},
	};

const TextureSettings_EnumEntry GAddress[] = {
		{TEXT("wrap"), TA_Wrap},
		{TEXT("clamp"), TA_Clamp},
		{TEXT("mirror"), TA_Mirror},
	};

const TextureSettings_EnumEntry GMipGen[] = {
		{TEXT("from_texture_group"), TMGS_FromTextureGroup},
		{TEXT("simple_average"), TMGS_SimpleAverage},
		{TEXT("sharpen0"), TMGS_Sharpen0},
		{TEXT("sharpen1"), TMGS_Sharpen1},
		{TEXT("sharpen2"), TMGS_Sharpen2},
		{TEXT("sharpen3"), TMGS_Sharpen3},
		{TEXT("sharpen4"), TMGS_Sharpen4},
		{TEXT("sharpen5"), TMGS_Sharpen5},
		{TEXT("sharpen6"), TMGS_Sharpen6},
		{TEXT("sharpen7"), TMGS_Sharpen7},
		{TEXT("sharpen8"), TMGS_Sharpen8},
		{TEXT("sharpen9"), TMGS_Sharpen9},
		{TEXT("sharpen10"), TMGS_Sharpen10},
		{TEXT("no_mipmaps"), TMGS_NoMipmaps},
		{TEXT("leave_existing_mips"), TMGS_LeaveExistingMips},
		{TEXT("blur1"), TMGS_Blur1},
		{TEXT("blur2"), TMGS_Blur2},
		{TEXT("blur3"), TMGS_Blur3},
		{TEXT("blur4"), TMGS_Blur4},
		{TEXT("blur5"), TMGS_Blur5},
		{TEXT("unfiltered"), TMGS_Unfiltered},
	};

const TextureSettings_EnumEntry GLODGroup[] = {
		{TEXT("world"), TEXTUREGROUP_World},
		{TEXT("worldnormalmap"), TEXTUREGROUP_WorldNormalMap},
		{TEXT("worldspecular"), TEXTUREGROUP_WorldSpecular},
		{TEXT("character"), TEXTUREGROUP_Character},
		{TEXT("characternormalmap"), TEXTUREGROUP_CharacterNormalMap},
		{TEXT("characterspecular"), TEXTUREGROUP_CharacterSpecular},
		{TEXT("weapon"), TEXTUREGROUP_Weapon},
		{TEXT("weaponnormalmap"), TEXTUREGROUP_WeaponNormalMap},
		{TEXT("weaponspecular"), TEXTUREGROUP_WeaponSpecular},
		{TEXT("vehicle"), TEXTUREGROUP_Vehicle},
		{TEXT("vehiclenormalmap"), TEXTUREGROUP_VehicleNormalMap},
		{TEXT("vehiclespecular"), TEXTUREGROUP_VehicleSpecular},
		{TEXT("cinematic"), TEXTUREGROUP_Cinematic},
		{TEXT("effects"), TEXTUREGROUP_Effects},
		{TEXT("effectsnotfiltered"), TEXTUREGROUP_EffectsNotFiltered},
		{TEXT("skybox"), TEXTUREGROUP_Skybox},
		{TEXT("ui"), TEXTUREGROUP_UI},
		{TEXT("lightmap"), TEXTUREGROUP_Lightmap},
		{TEXT("rendertarget"), TEXTUREGROUP_RenderTarget},
		{TEXT("mobileflattened"), TEXTUREGROUP_MobileFlattened},
		{TEXT("procbuilding_face"), TEXTUREGROUP_ProcBuilding_Face},
		{TEXT("procbuilding_lightmap"), TEXTUREGROUP_ProcBuilding_LightMap},
		{TEXT("shadowmap"), TEXTUREGROUP_Shadowmap},
		{TEXT("colorlookuptable"), TEXTUREGROUP_ColorLookupTable},
		{TEXT("terrain_heightmap"), TEXTUREGROUP_Terrain_Heightmap},
		{TEXT("terrain_weightmap"), TEXTUREGROUP_Terrain_Weightmap},
		{TEXT("bokeh"), TEXTUREGROUP_Bokeh},
		{TEXT("ieslightprofile"), TEXTUREGROUP_IESLightProfile},
		{TEXT("pixels2d"), TEXTUREGROUP_Pixels2D},
		{TEXT("hierarchicallod"), TEXTUREGROUP_HierarchicalLOD},
		{TEXT("impostor"), TEXTUREGROUP_Impostor},
		{TEXT("impostornormaldepth"), TEXTUREGROUP_ImpostorNormalDepth},
		{TEXT("8bitdata"), TEXTUREGROUP_8BitData},
		{TEXT("16bitdata"), TEXTUREGROUP_16BitData},
		{TEXT("project01"), TEXTUREGROUP_Project01},
		{TEXT("project02"), TEXTUREGROUP_Project02},
		{TEXT("project03"), TEXTUREGROUP_Project03},
		{TEXT("project04"), TEXTUREGROUP_Project04},
		{TEXT("project05"), TEXTUREGROUP_Project05},
		{TEXT("project06"), TEXTUREGROUP_Project06},
		{TEXT("project07"), TEXTUREGROUP_Project07},
		{TEXT("project08"), TEXTUREGROUP_Project08},
		{TEXT("project09"), TEXTUREGROUP_Project09},
		{TEXT("project10"), TEXTUREGROUP_Project10},
		{TEXT("project11"), TEXTUREGROUP_Project11},
		{TEXT("project12"), TEXTUREGROUP_Project12},
		{TEXT("project13"), TEXTUREGROUP_Project13},
		{TEXT("project14"), TEXTUREGROUP_Project14},
		{TEXT("project15"), TEXTUREGROUP_Project15},
	};

const TextureSettings_EnumEntry GSourceFormat[] = {
		{TEXT("invalid"), TSF_Invalid},
		{TEXT("g8"), TSF_G8},
		{TEXT("bgra8"), TSF_BGRA8},
		{TEXT("bgre8"), TSF_BGRE8},
		{TEXT("rgba16"), TSF_RGBA16},
		{TEXT("rgba16f"), TSF_RGBA16F},
		{TEXT("rgba8"), TSF_RGBA8},
		{TEXT("rgbe8"), TSF_RGBE8},
		{TEXT("g16"), TSF_G16},
	};

const TextureSettings_EnumEntry GPowerOfTwo[] = {
		{TEXT("none"), ETexturePowerOfTwoSetting::None},
		{TEXT("pad_to_power_of_two"), ETexturePowerOfTwoSetting::PadToPowerOfTwo},
		{TEXT("pad_to_square_power_of_two"), ETexturePowerOfTwoSetting::PadToSquarePowerOfTwo},
	};

const TextureSettings_EnumEntry GCompositeMode[] = {
		{TEXT("disabled"), CTM_Disabled},
		{TEXT("normal_roughness_to_red"), CTM_NormalRoughnessToRed},
		{TEXT("normal_roughness_to_green"), CTM_NormalRoughnessToGreen},
		{TEXT("normal_roughness_to_blue"), CTM_NormalRoughnessToBlue},
		{TEXT("normal_roughness_to_alpha"), CTM_NormalRoughnessToAlpha},
	};

const TextureSettings_EnumEntry GLossyCompression[] = {
		{TEXT("default"), TLCA_Default},
		{TEXT("none"), TLCA_None},
		{TEXT("lowest"), TLCA_Lowest},
		{TEXT("low"), TLCA_Low},
		{TEXT("medium"), TLCA_Medium},
		{TEXT("high"), TLCA_High},
		{TEXT("highest"), TLCA_Highest},
	};

const TextureSettings_EnumEntry GMipLoad[] = {
		{TEXT("default"), static_cast<int32>(ETextureMipLoadOptions::Default)},
		{TEXT("all_mips"), static_cast<int32>(ETextureMipLoadOptions::AllMips)},
		{TEXT("only_first_mip"), static_cast<int32>(ETextureMipLoadOptions::OnlyFirstMip)},
	};

const TextureSettings_EnumEntry GDownscaleOptions[] = {
		{TEXT("default"), static_cast<int32>(ETextureDownscaleOptions::Default)},
		{TEXT("unfiltered"), static_cast<int32>(ETextureDownscaleOptions::Unfiltered)},
		{TEXT("simple_average"), static_cast<int32>(ETextureDownscaleOptions::SimpleAverage)},
		{TEXT("sharpen0"), static_cast<int32>(ETextureDownscaleOptions::Sharpen0)},
		{TEXT("sharpen1"), static_cast<int32>(ETextureDownscaleOptions::Sharpen1)},
		{TEXT("sharpen2"), static_cast<int32>(ETextureDownscaleOptions::Sharpen2)},
		{TEXT("sharpen3"), static_cast<int32>(ETextureDownscaleOptions::Sharpen3)},
		{TEXT("sharpen4"), static_cast<int32>(ETextureDownscaleOptions::Sharpen4)},
		{TEXT("sharpen5"), static_cast<int32>(ETextureDownscaleOptions::Sharpen5)},
		{TEXT("sharpen6"), static_cast<int32>(ETextureDownscaleOptions::Sharpen6)},
		{TEXT("sharpen7"), static_cast<int32>(ETextureDownscaleOptions::Sharpen7)},
		{TEXT("sharpen8"), static_cast<int32>(ETextureDownscaleOptions::Sharpen8)},
		{TEXT("sharpen9"), static_cast<int32>(ETextureDownscaleOptions::Sharpen9)},
		{TEXT("sharpen10"), static_cast<int32>(ETextureDownscaleOptions::Sharpen10)},
	};

const TextureSettings_EnumEntry GColorSpace[] = {
		{TEXT("auto"), static_cast<int32>(ETextureSourceColorSpace::Auto)},
		{TEXT("linear"), static_cast<int32>(ETextureSourceColorSpace::Linear)},
		{TEXT("srgb"), static_cast<int32>(ETextureSourceColorSpace::SRGB)},
	};

FString TextureSettings_ToSnake(const FString& In){
		FString Out;
		for (int32 Index = 0; Index < In.Len(); ++Index)
		{
			const TCHAR Char = In[Index];
			if (Char == TEXT('_'))
			{
				Out.AppendChar(TEXT('_'));
				continue;
			}
			if (FChar::IsUpper(Char) && Index > 0)
			{
				const TCHAR Prev = In[Index - 1];
				const bool bPrevLowerOrDigit = FChar::IsLower(Prev) || FChar::IsDigit(Prev);
				const bool bNextLower = (Index + 1 < In.Len()) && FChar::IsLower(In[Index + 1]);
				if (bPrevLowerOrDigit || (FChar::IsUpper(Prev) && bNextLower))
				{
					if (Out.Len() == 0 || Out[Out.Len() - 1] != TEXT('_'))
					{
						Out.AppendChar(TEXT('_'));
					}
				}
			}
			Out.AppendChar(FChar::ToLower(Char));
		}
		return Out;
	}

bool TextureSettings_EnumNameMatches(const FString& Text, const TCHAR* Canonical, const TCHAR* Prefix){
		if (Text.Equals(Canonical, ESearchCase::IgnoreCase))
		{
			return true;
		}
		FString Stripped = Text;
		if (Prefix && Stripped.StartsWith(Prefix, ESearchCase::IgnoreCase))
		{
			Stripped.RightChopInline(FCString::Strlen(Prefix));
		}
		return TextureSettings_ToSnake(Stripped).Equals(Canonical, ESearchCase::IgnoreCase);
	}
}

#include "Utils/UnrealMCPUtilsAssets.inl"
#include "Utils/UnrealMCPUtilsSerialization.inl"
#include "Utils/UnrealMCPUtilsWidget.inl"
#include "Utils/UnrealMCPUtilsTexture.inl"
#include "Utils/UnrealMCPUtilsCurve.inl"
#include "Utils/UnrealMCPUtilsLevel.inl"
#include "Utils/UnrealMCPUtilsImport.inl"
#include "Utils/UnrealMCPUtilsAI.inl"
#include "Utils/UnrealMCPUtilsParams.inl"
#include "Utils/UnrealMCPMethodCatalog.inl"
