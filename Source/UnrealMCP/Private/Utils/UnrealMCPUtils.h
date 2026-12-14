#pragma once

#include "CoreMinimal.h"
#include "AlphaBlend.h"
#include "Components/SplineComponent.h"
#include "Curves/RichCurve.h"
#include "IUnrealMCPHandler.h"
#include "AssetRegistry/AssetData.h"
#include "Layout/Margin.h"
#include "Engine/EngineTypes.h"
#include "Logging/MessageLog.h"

class UObject;
class UWorld;
class UTexture;
class UFactory;
class UBlueprint;
class UClass;
class UScriptStruct;
class UEnum;
class UPackage;
class UWidget;
class UWidgetAnimation;
class UWidgetBlueprint;
class UWidgetTree;
class USkeletalMeshSocket;
class USkeleton;
class UMovieScene;
class UMovieSceneSection;
class UWorld;
class ULevel;
class AActor;
class UActorComponent;
class USkeletalMeshComponent;
class USkeletalMesh;
class UAnimationAsset;
struct FReferenceSkeleton;
struct FEdGraphPinType;
struct FEdGraphTerminalType;
struct FMovieSceneFloatChannel;
struct FMovieSceneFloatValue;
enum EBlueprintType;

struct FUnrealMCPWidgetLookup
{
	UWidget* Widget = nullptr;
	UWidgetBlueprint* Owner = nullptr;
	bool bInherited = false;
	bool bNested = false;
	FString TreePath;
	FString Code;
	FString Message;
	TSharedPtr<FJsonObject> Details;
};

struct FUnrealMCPStatus
{
	bool bOk = true;
	FString Code;
	FString Message;
	TSharedPtr<FJsonObject> Details;

	static FUnrealMCPStatus Ok()
	{
		return FUnrealMCPStatus();
	}

	static FUnrealMCPStatus Fail(const TCHAR* InCode, const FString& InMessage)
	{
		FUnrealMCPStatus Status;
		Status.bOk = false;
		Status.Code = InCode;
		Status.Message = InMessage;
		return Status;
	}

	static FUnrealMCPStatus Fail(
		const TCHAR* InCode,
		const FString& InMessage,
		const TSharedPtr<FJsonObject>& InDetails)
	{
		FUnrealMCPStatus Status;
		Status.bOk = false;
		Status.Code = InCode;
		Status.Message = InMessage;
		Status.Details = InDetails;
		return Status;
	}
};

DECLARE_LOG_CATEGORY_EXTERN(LogUnrealMCP, Log, All);

enum class EUnrealMCPKeyInterp : uint8
{
	Cubic,
	Linear,
	Constant
};

struct FUnrealMCPTimedKey
{
	double Time = 0.0;
	FFrameNumber Frame;
	TSharedPtr<FJsonObject> Object;
};

struct FUnrealMCPAssetPath
{
	FString PackageName;
	FString PackagePath;
	FString AssetName;
	FString RawAssetName;
	FString ObjectPath;
};

struct FUnrealMCPTextureSettings
{
	bool bSRGB = false;
	int32 Compression = 0;
	int32 Quality = 0;
	bool bCompressionNoAlpha = false;
	int32 MaxTextureSize = 0;
	int32 LODGroup = 0;
	int32 LODBias = 0;
	int32 MipGen = 0;
	int32 Filter = 0;
	bool bNeverStream = false;
	bool bFlipGreenChannel = false;
	float AdjustBrightness = 1.0f;
	float AdjustBrightnessCurve = 1.0f;
	float AdjustVibrance = 0.0f;
	float AdjustSaturation = 1.0f;
	float AdjustRGBCurve = 1.0f;
	float AdjustHue = 0.0f;
	float AdjustMinAlpha = 0.0f;
	float AdjustMaxAlpha = 1.0f;
	bool bChromaKey = false;
	float ChromaKeyThreshold = 0.0f;
	FColor ChromaKeyColor = FColor::Green;
	int32 PowerOfTwo = 0;
	FColor PaddingColor = FColor::Black;
	bool bVirtualTextureStreaming = false;
	UTexture* CompositeTexture = nullptr;
	int32 CompositeMode = 0;
	float CompositePower = 1.0f;
	bool bDeferCompression = false;
	int32 LossyCompression = 0;
	bool bDitherMipMapAlpha = false;
	FVector4 AlphaCoverageThresholds = FVector4(0.0f, 0.0f, 0.0f, 0.0f);
	bool bPreserveBorder = false;
	bool bForcePVRTC4 = false;
	bool bUseLegacyGamma = false;
	int32 MipLoad = 0;
	float Downscale = 0.0f;
	int32 DownscaleOptions = 0;
};

struct FUnrealMCPTextureSource
{
	bool bValid = false;
	int32 SizeX = 0;
	int32 SizeY = 0;
	int32 SliceCount = 0;
	int32 SourceMipCount = 0;
	int32 BlockCount = 0;
	int32 LayerCount = 0;
	FString SourceFormat;
};

struct FUnrealMCPJsonFieldSet
{
	bool bAll = true;
	TSet<FString> Fields;

	bool Matches(const TCHAR* Field) const
	{
		return bAll || Fields.Contains(FString(Field));
	}
};

struct FUnrealMCPPropertyPage
{
	TSharedPtr<FJsonObject> Page;
	TArray<FString> Keys;
	int32 Total = 0;
	int32 Offset = 0;
	int32 Limit = 0;
	int32 Count = 0;
	bool bTruncated = false;
};

struct FUnrealMCPResolvedPropertyPath
{
	FProperty* Property = nullptr;
	FProperty* ArrayOwnerProperty = nullptr;
	void* ValuePtr = nullptr;
	void* ContainerData = nullptr;
	UScriptStruct* ContainerStruct = nullptr;
	UObject* ContainerObject = nullptr;
	TArray<FString> Segments;
	FString CanonicalPath;
};

class FUnrealMCPDirtyGuard
{
public:
	explicit FUnrealMCPDirtyGuard(const UObject* Object);
	void Restore();

private:
	TWeakObjectPtr<class UPackage> Package;
	bool bWasDirty = false;
};

// Reverts the checkout and dirty state of a write that fails after CheckoutForEdit.
// Construct it before CheckoutForEdit (Capture runs inside CheckoutForEdit) and call
// Commit() on every success path; the destructor otherwise restores the pre-write state.
class FUnrealMCPCheckoutGuard
{
public:
	FUnrealMCPCheckoutGuard();
	~FUnrealMCPCheckoutGuard();

	void Capture(class UPackage* InPackage);
	void Commit() { bCommitted = true; }

private:
	void Revert();

	TArray<FString> FilesToRevert;
	TWeakObjectPtr<class UPackage> Package;
	bool bWasDirty = false;
	bool bCommitted = false;
};

struct FUnrealMCPImportResult
{
	TArray<FString> ImportedObjectPaths;
	FString PrimaryObjectPath;
};

class FUnrealMCPUtils
{
public:
	static FString JsonToString(const TSharedPtr<FJsonObject>& Object);
	static TSharedPtr<FJsonObject> StringToJson(const FString& JsonString, FString& OutError);

	static FString GetStringParam(const TSharedPtr<FJsonObject>& Params, const FString& Key, const FString& DefaultValue = FString());
	static bool GetBoolParam(const TSharedPtr<FJsonObject>& Params, const FString& Key, bool bDefaultValue = false);
	static int32 GetIntParam(const TSharedPtr<FJsonObject>& Params, const FString& Key, int32 DefaultValue = 0);
	static bool TryReadPresentInt(const TSharedPtr<FJsonObject>& Params, const FString& Key, bool& bPresent, int32& OutValue, FString& OutError);
	static bool TryReadPresentBool(const TSharedPtr<FJsonObject>& Params, const FString& Key, bool& bPresent, bool& OutValue, FString& OutError);
	static bool TryReadPresentNumber(const TSharedPtr<FJsonObject>& Params, const FString& Key, bool& bPresent, double& OutValue, FString& OutError);
	static bool TryReadPresentString(const TSharedPtr<FJsonObject>& Params, const FString& Key, bool& bPresent, FString& OutValue, FString& OutError);
	static double GetNumberParam(const TSharedPtr<FJsonObject>& Params, const FString& Key, double DefaultValue = 0.0);
	static bool ReadIntRange(
		const TSharedPtr<FJsonObject>& Params,
		const FString& Key,
		int32 DefaultValue,
		int32 MinValue,
		int32 MaxValue,
		int32& OutValue,
		FUnrealMCPResult& OutError);
	static bool ReadNumberRange(
		const TSharedPtr<FJsonObject>& Params,
		const FString& Key,
		double DefaultValue,
		double MinValue,
		double MaxValue,
		double& OutValue,
		FUnrealMCPResult& OutError);
	static bool ReadNumber(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		bool bRequired,
		bool& bPresent,
		double& OutValue,
		FString& OutError);
	static bool DefaultsEqual(float A, float B);
	static const TCHAR* CompileSeverityName(EMessageSeverity::Type Severity);
	static bool ReadBoolParam(
		const TSharedPtr<FJsonObject>& Params,
		const FString& Key,
		bool bDefaultValue,
		bool& OutValue,
		FUnrealMCPResult& OutError);
	static bool ReadStringParam(
		const TSharedPtr<FJsonObject>& Params,
		const FString& Key,
		const FString& DefaultValue,
		FString& OutValue,
		FUnrealMCPResult& OutError);
	// Presence-aware readers: bOutPresent stays false when the key is absent, so callers can
	// distinguish "not provided" from an explicit 0 without using 0 as a sentinel.
	static bool ReadOptionalInt(
		const TSharedPtr<FJsonObject>& Params,
		const FString& Key,
		int32 MinValue,
		int32 MaxValue,
		bool& bOutPresent,
		int32& OutValue,
		FUnrealMCPResult& OutError);
	static bool ReadOptionalNumber(
		const TSharedPtr<FJsonObject>& Params,
		const FString& Key,
		double MinValue,
		double MaxValue,
		bool& bOutPresent,
		double& OutValue,
		FUnrealMCPResult& OutError);
	static bool ReadPage(
		const TSharedPtr<FJsonObject>& Params,
		int32 DefaultLimit,
		int32 MaxLimit,
		int32& OutOffset,
		int32& OutLimit,
		FUnrealMCPResult& OutError);
	static bool ReadPageRange(
		const TSharedPtr<FJsonObject>& Params,
		int32 DefaultLimit,
		int32 MinLimit,
		int32 MaxLimit,
		int32& OutOffset,
		int32& OutLimit,
		FUnrealMCPResult& OutError);
	static bool ReadStringArrayParam(
		const TSharedPtr<FJsonObject>& Params,
		const FString& Key,
		int32 MinItems,
		int32 MaxItems,
		bool bRequired,
		TArray<FString>& OutValues,
		FUnrealMCPResult& OutError);
	static bool ReadEnumParam(
		const TSharedPtr<FJsonObject>& Params,
		const FString& Key,
		const TArray<FString>& Allowed,
		const FString& DefaultValue,
		FString& OutValue,
		FUnrealMCPResult& OutError,
		bool bCaseSensitive = false);
	// Rejects unknown keys in a nested object. Path is used in the message ("actors[3]",
	// "root.properties"); Index < 0 omits details.index.
	static bool ValidateObjectKeys(
		const TSharedPtr<FJsonObject>& Object,
		const TArray<FString>& Allowed,
		const FString& Path,
		int32 Index,
		FUnrealMCPResult& OutError);
	static TSharedPtr<FJsonObject> GetObjectParam(const TSharedPtr<FJsonObject>& Params, const FString& Key);
	static TArray<FString> GetStringArrayParam(const TSharedPtr<FJsonObject>& Params, const FString& Key);
	static FString JoinMessages(const TArray<FString>& Messages, int32 MaxItems = 8);
	static TArray<FString> SuggestNameMatches(const TArray<FString>& Candidates, const FString& Wanted, int32 MaxItems = 5);

	// Cancellation channel for long scans. The dispatcher records the id of the request it is
	// about to run; editor.cancel_request sets the target from the client thread; scan loops
	// poll ConsumeCancelRequest and stop with stopped_reason=cancelled.
	static void SetCurrentRequestId(const FString& RequestId);
	static void ClearCurrentRequestId();
	static bool RequestCancel(const FString& RequestId);
	static bool ConsumeCancelRequest();
	static FString SuggestNames(const TArray<FString>& Candidates, const FString& Wanted, int32 MaxItems = 5);
	static TArray<FString> SkeletonBoneNames(const USkeleton* Skeleton);
	static FString SuggestBoneNames(const USkeleton* Skeleton, const FString& BoneName);
	static const TArray<FString>* GetMethodNames(const FString& Namespace);
	static FUnrealMCPResult MethodNotFoundError(const FString& Namespace, const FString& Method);
	static void CollectActors(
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
		FString& OutStoppedReason);
	static void SortActorsByLevelAndName(TArray<AActor*>& Actors);

	static bool ParseAssetPath(const FString& InPath, FUnrealMCPAssetPath& OutPath, FString& OutError);
	static FAssetData FindAssetData(const FString& InPath, FString& OutError);
	static FAssetData FindAssetData(
		const FString& InPath,
		FString& OutError,
		TArray<FString>& OutSuggestions,
		bool bCollectSuggestions = true);
	static TSharedPtr<FJsonObject> NotFoundDetails(
		const FString& Kind,
		const FString& Requested,
		const TArray<FString>& Candidates);
	static TSharedPtr<FJsonObject> TextIdentityToJson(const FText& Text);
	static FUnrealMCPResult NotFoundError(
		const FString& Code,
		const FString& Kind,
		const FString& Requested,
		const FString& Message,
		const TArray<FString>& Candidates);
	static TArray<FString> BlueprintGraphNames(const UBlueprint* Blueprint);
	static TSharedPtr<FJsonObject> AssetNotFoundDetails(const FString& InPath, const TArray<FString>& Candidates);
	static TSharedPtr<FJsonObject> FunctionNotFoundDetails(
		const FString& FunctionName,
		const FString& ClassName,
		const TArray<FString>& Candidates);
	static UObject* LoadAsset(const FString& InPath, FString& OutError, bool bFollowRedirectors = true);
	static UObject* LoadAssetRaw(const FString& InPath, FString& OutError)
	{
		return LoadAsset(InPath, OutError, false);
	}
	static UBlueprint* ResolveBlueprintObject(UObject* Object);
	static TSharedPtr<FJsonObject> CompileBlueprint(UBlueprint* Blueprint);
	static FString BlendOptionToString(EAlphaBlendOption Option);
	static FString BlueprintTypeToString(EBlueprintType Type);
	static bool ParseBlendOption(const FString& Text, EAlphaBlendOption& OutOption, FString& OutError);
	template <typename T>
	static T* LoadAssetOfClass(const FString& InPath, FString& OutError)
	{
		UObject* Object = LoadAsset(InPath, OutError);
		if (!Object)
		{
			return nullptr;
		}
		T* Typed = Cast<T>(Object);
		if (!Typed)
		{
			OutError = FString::Printf(TEXT("Asset '%s' is not a %s"), *InPath, *T::StaticClass()->GetName());
			return nullptr;
		}
		return Typed;
	}
	template <typename T>
	static T* LoadExactAsset(const TSharedPtr<FJsonObject>& Params, const TCHAR* TypeCode, FString& OutCode, FString& OutError)
	{
		const FString Path = GetStringParam(Params, TEXT("path"));
		if (Path.IsEmpty() || Path.Contains(TEXT("*")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("Exact asset path is required");
			return nullptr;
		}

		UObject* Object = LoadAsset(Path, OutError);
		if (!Object)
		{
			OutCode = TEXT("AssetNotFound");
			return nullptr;
		}

		T* Typed = Cast<T>(Object);
		if (!Typed)
		{
			OutCode = TypeCode;
			OutError = FString::Printf(TEXT("Asset '%s' is not a %s"), *Path, *T::StaticClass()->GetName());
			return nullptr;
		}
		return Typed;
	}
	template <typename T>
	static T* LoadExactClassAsset(const TSharedPtr<FJsonObject>& Params, const TCHAR* TypeCode, FString& OutCode, FString& OutError)
	{
		const FString Path = GetStringParam(Params, TEXT("path"));
		if (Path.IsEmpty() || Path.Contains(TEXT("*")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("Exact asset path is required");
			return nullptr;
		}

		UObject* Object = LoadAsset(Path, OutError);
		if (!Object)
		{
			OutCode = TEXT("AssetNotFound");
			return nullptr;
		}
		if (Object->GetClass() != T::StaticClass())
		{
			OutCode = TypeCode;
			OutError = FString::Printf(TEXT("Asset '%s' is not a %s"), *Path, *T::StaticClass()->GetName());
			return nullptr;
		}
		return static_cast<T*>(Object);
	}

	static UClass* ResolveClass(const FString& InName, FString& OutError);
	static TArray<FString> ClassNameCandidates();
	static UClass* ResolveBlackboardKeyTypeClass(const FString& InName, FString& OutError);
	static const TArray<FString>& BlackboardKeyTypeNames();
	static TSharedPtr<FJsonObject> DescribeBlackboardKeyType(const class UBlackboardKeyType* KeyType);
	static UEdGraphNode* ResolveGraphNodeByGuidPrefix(
		class UEdGraph* Graph,
		const FString& GuidText,
		TArray<class UEdGraphNode*>& OutCandidates,
		FString& OutError);
	static UEdGraphNode* ResolveGraphNodeByGuidPrefix(
		const TArray<class UEdGraphNode*>& Nodes,
		const FString& GuidText,
		TArray<class UEdGraphNode*>& OutCandidates,
		FString& OutError);
	static FUnrealMCPResult ClassNotFoundError(
		const FString& InName,
		const FString& Message = FString(),
		const TArray<FString>* ExtraCandidates = nullptr);
	static FUnrealMCPResult ClassNotFoundErrorForCandidates(
		const FString& InName,
		const FString& Message,
		const TArray<FString>& Candidates);
	static UScriptStruct* ResolveStruct(const FString& InName, FString& OutError);
	static UEnum* ResolveEnum(const FString& InName, FString& OutError);

	static FString AssetPathOrEmpty(const UObject* Object);
	static FString SlotNameString(const FName& Name);
	static FString EnumeratorShortName(const FString& FullName);
	static TSharedPtr<FJsonObject> MaterialSlotToJson(int32 Index, const FName& SlotName, const UObject* Material);
	template<typename MaterialType>
	static TArray<TSharedPtr<FJsonValue>> MaterialSlotsToJson(const TArray<MaterialType>& Materials)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		Values.Reserve(Materials.Num());
		for (int32 Index = 0; Index < Materials.Num(); ++Index)
		{
			Values.Add(MakeShared<FJsonValueObject>(MaterialSlotToJson(Index, Materials[Index].MaterialSlotName, Materials[Index].MaterialInterface)));
		}
		return Values;
	}
	static bool ResolveMaterialSlot(
		const TArray<FName>& SlotNames,
		const TSharedPtr<FJsonObject>& Params,
		int32& OutIndex,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr);
	static TSharedPtr<FJsonObject> NamedTransformToJson(
		const FString& Name,
		const FVector& Location,
		const FRotator& Rotation,
		const FVector& Scale,
		int32 Index = INDEX_NONE);
	static bool ResolveJsonValues(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* SingleNameKey,
		bool bRequired,
		TSharedPtr<FJsonObject>& OutValues,
		FString& OutError);
	static bool ParseJsonFieldSet(
		const TSharedPtr<FJsonObject>& Params,
		const FString& Key,
		const TArray<FString>& AllowedFields,
		FUnrealMCPJsonFieldSet& OutFields,
		FString& OutError);
	static TArray<TSharedPtr<FJsonValue>> PageJsonValues(
		const TArray<TSharedPtr<FJsonValue>>& Values,
		int32 Offset,
		int32 Limit,
		int32* OutTotal = nullptr);
	static void ApplyArrayPaging(
		const TSharedPtr<FJsonObject>& Payload,
		const TCHAR* Field,
		const TSharedPtr<FJsonObject>& Params);
	static void ApplyArrayPaging(
		const TSharedPtr<FJsonObject>& Payload,
		const TCHAR* Field,
		int32 Offset,
		int32 Limit);
	static const TArray<FString>& GetAssetDataFieldNames();
	static TSharedPtr<FJsonObject> AssetDataToJson(
		const FAssetData& AssetData,
		bool bIncludeTags = false,
		const FUnrealMCPJsonFieldSet* Fields = nullptr);
	static TSharedPtr<FJsonObject> VectorToJson(const FVector& Value);
	static TSharedPtr<FJsonObject> Vector2ToJson(const FVector2D& Value);
	static TSharedPtr<FJsonObject> MarginToJson(const FMargin& Value);
	static TSharedPtr<FJsonObject> ColorToJson(const FLinearColor& Value);
	static TSharedPtr<FJsonObject> RotatorToJson(const FRotator& Value);
	static bool ReadPartialVector(const TSharedPtr<FJsonObject>& Params, const FString& Key, FVector& InOut, bool& bPresent, FString& OutError);
	static bool ReadPartialRotator(const TSharedPtr<FJsonObject>& Params, const FString& Key, FRotator& InOut, bool& bPresent, FString& OutError);
	static bool ApplySkeletalSocketFields(
		USkeletalMeshSocket* Socket,
		const USkeleton* BoneSkeleton,
		const FReferenceSkeleton* BoneRefSkeleton,
		const TSharedPtr<FJsonObject>& Params,
		bool bCreating,
		FString& OutError,
		FString* OutCode = nullptr);
	static FString GetAssetFilesystemPath(const FAssetData& AssetData);
	static void CollectDirtyPackages(TArray<class UPackage*>& OutPackages);
	static TArray<TSharedPtr<FJsonValue>> DirtyPackagesToJson(
		const TArray<class UPackage*>& Packages,
		const FUnrealMCPJsonFieldSet* Fields = nullptr);
	static void SummarizePackage(FName PackageName, FString& OutObjectPath, FString& OutClass);
	static FString PackageFilesystemPath(const class UPackage* Package);

	static void PrepareTransactional(UObject* Object);
	static bool CheckoutForEdit(UObject* Asset, FString& OutError, FUnrealMCPCheckoutGuard* Guard = nullptr);
	static bool CheckoutPackage(UPackage* Package, FString& OutError);
	static bool CheckoutPackageForDelete(UPackage* Package, FString& OutError);
	static UPackage* CreateAssetPackage(const FString& Path, FUnrealMCPAssetPath& OutParsed, FString& OutCode, FString& OutError);
	static void RegisterCreatedAsset(UObject* Asset);
	static bool SavePackageForAsset(UObject* Asset, FString& OutError);
	static bool CheckoutLevelPackages(
		ULevel* Level,
		bool bIncludeRelated,
		TArray<FString>& OutCheckedOut,
		TArray<FString>& OutRelated,
		FString& OutError);
	static bool SaveLoadedLevel(
		ULevel* Level,
		FString& OutCode,
		FString& OutError,
		bool bCheckoutRelated = true,
		TArray<FString>* OutCheckedOut = nullptr,
		TArray<FString>* OutRelated = nullptr);
	static bool CheckoutAndSave(UObject* Asset, bool bSave, FString& OutError, FString* OutCode = nullptr);
	static bool SaveNewAsset(UObject* Asset, bool bSave, FString& OutError);
	static void DiscardNewAsset(UObject* Asset);
	static void AddWriteStateJson(
		const TSharedPtr<FJsonObject>& Payload,
		const UObject* Object,
		bool bSaveRequested = false,
		bool bSaved = false);
	static FUnrealMCPResult FinishAssetWrite(UObject* Asset, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload, bool bNewAsset = false);
	static TSet<FString> SnapshotFolderAssets(const FString& FolderPath);
	static bool ImportAssetFile(
		const FString& File,
		const FString& DestinationPath,
		const FString& DestinationName,
		UFactory* Factory,
		UObject* Options,
		bool bReplace,
		FUnrealMCPImportResult& OutResult,
		FString& OutCode,
		FString& OutError);
	static bool SaveImportedObject(
		const FString& ObjectPath,
		bool bSave,
		bool bWasExisting,
		FString& OutCode,
		FString& OutError);
	static FUnrealMCPResult DeleteAssetObject(UObject* Asset, bool bForce = false);
	static FUnrealMCPResult DeleteAssetObjects(const TArray<UObject*>& Assets, bool bForce = false);
	static FUnrealMCPResult EnsureAssetEditorsClosed(const TArray<UObject*>& Assets, bool bForce);
	static TArray<UObject*> TransientReferencers(const TArray<UObject*>& Assets);
	static TSharedPtr<FJsonObject> MemoryReferencerDetails(const TArray<UObject*>& Assets, int32 MaxItems);

	static TSharedPtr<FJsonObject> StructToJson(const UScriptStruct* Struct, const void* Data);
	enum class EUnrealMCPMatchMode : uint8
	{
		Eq,
		Contains,
		Regex,
	};
	static bool ParseMatchMode(const FString& Text, EUnrealMCPMatchMode& OutMode);
	static TSharedPtr<FJsonObject> ProjectObject(
		const TSharedPtr<FJsonObject>& Source,
		const struct FUnrealMCPJsonFieldSet& Fields);
	static bool JsonValueMatches(
		const TSharedPtr<FJsonValue>& Actual,
		const TSharedPtr<FJsonValue>& Expected,
		EUnrealMCPMatchMode Mode,
		bool bCaseSensitive,
		FString& OutError);
	static bool ReadPropertyFilters(
		const TSharedPtr<FJsonObject>& Params,
		TArray<TPair<FString, TSharedPtr<FJsonValue>>>& OutFilters,
		FString& OutError);
	static bool StructPropertyToJson(
		const UScriptStruct* Struct,
		const void* Data,
		const FString& FieldName,
		TSharedPtr<FJsonValue>& OutValue,
		FString& OutError);
	static bool JsonToStruct(const TSharedPtr<FJsonObject>& Json, const UScriptStruct* Struct, void* Data, FString& OutError);
	static bool ApplyJsonFieldsToStruct(
		const TSharedPtr<FJsonObject>& Json,
		const UScriptStruct* Struct,
		void* Data,
		FString& OutError,
		TArray<FString>* OutAppliedFields = nullptr);
	static bool IsEditableObjectProperty(const FProperty* Property);
	static TArray<TSharedPtr<FJsonValue>> DescribeEditableProperties(const UClass* Class);
	static bool EditableObjectToJson(const UObject* Object, TSharedPtr<FJsonObject>& OutJson, FString& OutError);
	static bool EditablePropertyToJson(const UObject* Object, const FString& FieldName, TSharedPtr<FJsonValue>& OutValue, FString& OutError);
	static const TArray<FString>& ActorFieldNames();
	static TSharedPtr<FJsonObject> ActorToJson(
		const AActor* Actor,
		const FUnrealMCPJsonFieldSet* Fields = nullptr,
		bool bIncludeEditorName = false);
	static bool ProjectAndPageProperties(
		const TSharedPtr<FJsonObject>& Source,
		const TArray<TSharedPtr<FJsonValue>>* FieldValues,
		int32 Offset,
		int32 Limit,
		FUnrealMCPPropertyPage& OutPage,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>& OutDetails);
	static bool WritePropertyPage(
		const TSharedPtr<FJsonObject>& Source,
		const TSharedPtr<FJsonObject>& Params,
		const TSharedPtr<FJsonObject>& Payload,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>& OutDetails);
	static bool ReadPropertyPageParams(
		const TSharedPtr<FJsonObject>& Params,
		const TArray<TSharedPtr<FJsonValue>>*& OutFields,
		int32& OutOffset,
		int32& OutLimit,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>& OutDetails);
	static bool ReadSpatialFilter(
		const TSharedPtr<FJsonObject>& Params,
		bool& bOutHasSpatial,
		FVector& OutNear,
		double& OutRadius,
		bool& bOutNearest,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>& OutDetails);
	static bool PatchEditableObjectProperties(
		UObject* Object,
		const TSharedPtr<FJsonObject>& Json,
		FString& OutError,
		TArray<FString>* OutAppliedFields = nullptr,
		bool bValidateOnly = false);
	static TSharedPtr<FJsonObject> DescribeStruct(const UScriptStruct* Struct);
	static TSharedPtr<FJsonObject> DescribeProperty(const FProperty* Property);

	static FString ExportPropertyValue(const FProperty* Property, const void* Container);
	static TSharedPtr<FJsonValue> JsonValueFromExportText(const FProperty* Property, const FString& ExportText);
	static FString JsonValueToImportText(const TSharedPtr<FJsonValue>& Value);

	struct FObjectPathSegment
	{
		FString Segment;
		FString Property;
		FString Class;
		FString ResolvedVia;
		UObject* Object = nullptr;
	};

	static bool ResolveObjectPropertyPath(
		UObject* Root,
		const TArray<FString>& Segments,
		int32 MaxDepth,
		TArray<FObjectPathSegment>& OutSegments,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr);

	static FUnrealMCPResult DescribeObjectPath(
		UObject* Root,
		const TArray<FString>& Segments,
		int32 MaxDepth,
		const FString& TargetKind,
		const FString& PropertyPath,
		const FString& Mode,
		const FString& Property,
		int32 MaxProperties,
		const TArray<TSharedPtr<FJsonValue>>* PropertyFields = nullptr,
		int32 PropertyOffset = 0,
		int32 PropertyLimit = -1);

	static bool HasPropertyPathSyntax(const FString& Name);
	static bool ResolvePropertyPath(
		UObject* Root,
		const FString& Path,
		int32 MaxDepth,
		FUnrealMCPResolvedPropertyPath& OutResolved,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr);
	static bool ReadPropertyPathValue(
		UObject* Root,
		const FString& Path,
		int32 MaxDepth,
		TSharedPtr<FJsonValue>& OutValue,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr);
	static bool WritePropertyPathValue(
		UObject* Root,
		const FString& Path,
		const TSharedPtr<FJsonValue>& Value,
		int32 MaxDepth,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr,
		bool bValidateOnly = false);
	static bool ApplyObjectPropertiesWithPaths(
		UObject* Target,
		const TSharedPtr<FJsonObject>& Values,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr,
		bool bValidateOnly = false);

	static bool GetObjectPropertyJson(UObject* Object, const FString& PropertyName, TSharedPtr<FJsonValue>& OutValue, FString& OutError);
	static bool ImportPropertyValue(const FProperty* Property, void* Container, UObject* Owner, const FString& ValueText, FString& OutError);
	static bool SetObjectPropertiesFromJson(UObject* Object, const TSharedPtr<FJsonObject>& Values, FString& OutError);
	static TSharedPtr<FJsonObject> DumpObjectProperties(UObject* Object);

	static bool ParsePinType(const FString& TypeName, const FString& Container, const FString& ValueType, FEdGraphPinType& OutPinType, FString& OutError);
	static FString PinTypeToString(const FEdGraphPinType& PinType);
	static FString TerminalTypeToString(const FEdGraphTerminalType& TerminalType);
	static FString ContainerTypeToString(const FEdGraphPinType& PinType);

	static void ReleaseToTransient(UObject* Object);
	static UWidget* FindWidgetInTree(UWidgetBlueprint* WidgetBlueprint, const FString& Name);
	static TArray<FString> WidgetTreeNames(UWidgetBlueprint* WidgetBlueprint);
	static TArray<FString> WidgetAnimationNames(UWidgetBlueprint* WidgetBlueprint);
	static FString WidgetAnimationNotFoundMessage(UWidgetBlueprint* WidgetBlueprint, const FString& Name);
	static FUnrealMCPResult WidgetAnimationNotFoundError(
		UWidgetBlueprint* WidgetBlueprint,
		const FString& Name);
	static bool WidgetBlueprintHasSourceWidgets(UWidgetBlueprint* WidgetBlueprint);
	static UWidgetBlueprint* GetParentWidgetBlueprint(UWidgetBlueprint* WidgetBlueprint);
	static UWidgetBlueprint* FindOwningWidgetTree(UWidgetBlueprint* WidgetBlueprint, bool& bOutInherited);
	static UWidgetBlueprint* FindAncestorWidgetTree(UWidgetBlueprint* WidgetBlueprint);
	static UWidgetBlueprint* GetUserWidgetBlueprint(const UWidget* Widget);
	static FUnrealMCPWidgetLookup ResolveWidgetForRead(UWidgetBlueprint* WidgetBlueprint, const FString& Name);
	static FUnrealMCPWidgetLookup ResolveWidgetForWrite(UWidgetBlueprint* WidgetBlueprint, const FString& Name);
	static UWidgetAnimation* FindWidgetAnimationByName(UWidgetBlueprint* WidgetBlueprint, const FString& Name);
	static UWidget* FindNamedSlotHost(UWidgetTree* WidgetTree, UWidget* Content, FName& OutSlotName);
	static bool IsInstantiableWidgetClass(UClass* WidgetClass, FString& OutError);
	static FUnrealMCPStatus ValidateWidgetName(UWidgetBlueprint* WidgetBlueprint, const FString& Name, const FName ExistingName);
	static FUnrealMCPStatus CheckWidgetCircularReference(UWidgetBlueprint* WidgetBlueprint, UWidget* Widget);
	static FUnrealMCPStatus AttachWidgetToParent(
		UWidgetBlueprint* WidgetBlueprint,
		UWidget* Widget,
		UWidget* Parent,
		bool bHasIndex,
		int32 Index,
		const FString& SlotName);

	static FString NormalizeLevelPackage(const FString& LevelPath);
	static UWorld* GetEditorWorld(FString& OutError);
	static bool IsPlayActive();
	static FUnrealMCPResult RejectEditorBusy();
	static FUnrealMCPResult RejectIfBuildRunning();
	static bool IsPackageOnDisk(const UPackage* Package);
	static bool ParseTraceChannel(const FString& Name, ECollisionChannel& OutChannel);
	static FUnrealMCPResult AssetLoadFailed(
		const TSharedPtr<FJsonObject>& Params, const FString& Message);
	static FUnrealMCPResult ActorLookupError(
		UWorld* World, const TSharedPtr<FJsonObject>& Params, const FString& Error);

	// PIE instance of a registered world context, or INDEX_NONE.
	static int32 PieInstanceOf(const UWorld* World);
	// Resolves the play world selected by the optional "pie_instance" param.
	static FUnrealMCPResult ResolvePlayWorld(
		const TSharedPtr<FJsonObject>& Params, UWorld*& OutWorld, int32& OutPieInstance);
	// Resolves the "world" param (editor|pie, default editor) plus the optional "pie_instance".
	static FUnrealMCPResult ResolveWorld(
		const TSharedPtr<FJsonObject>& Params, UWorld*& OutWorld, int32& OutPieInstance);
	// Resolves a tool "target": a full object path, or an actor name/label in World.
	static UObject* ResolveTargetObject(
		UWorld* World,
		const FString& Target,
		const FString& LevelPath,
		FString& OutCode,
		FString& OutError);

	// ActorNotFound with up to five candidate object names or labels from the world.
	static FUnrealMCPResult ActorNotFoundError(
		UWorld* World, const FString& Name, const FString& LevelPath, const FString& Message);

	// Component rows shared by level_get_actor (editor and PIE) and level_list_components.
	static TSharedPtr<FJsonObject> ActorComponentToJson(const AActor* Actor, const UActorComponent* Component);
	static void CollectSortedComponents(const AActor* Actor, TArray<UActorComponent*>& OutComponents);
	static void WriteComponentPage(
		AActor* Actor,
		const TSharedPtr<FJsonObject>& Params,
		int32 Offset,
		int32 Limit,
		const FUnrealMCPJsonFieldSet& Fields,
		TSharedPtr<FJsonObject>& Payload);

	// Checkout journal: the dispatcher wraps every tool call, records the packages this call
	// checked out, and reverts them plus their dirty flags when the call returns an error.
	static void BeginCheckoutJournal();
	static void CommitCheckoutJournal();
	static void RollbackCheckoutJournal();
	static void RecordCheckout(class UPackage* Package, const FString& Filename, bool bWasReadOnly);
	static ULevel* FindLoadedLevel(UWorld* World, const FString& LevelPath, bool& bOutSpecified, FString& OutError);
	static AActor* FindActorByIdentity(UWorld* World, const FString& Name, const FString& LevelPath, FString& OutCode, FString& OutError);
	static bool MatchesNameFilter(const FString& Value, const FString& Filter);
	static UActorComponent* FindActorComponent(AActor* Actor, const FString& ComponentName, FString& OutError);
	static TArray<TSharedPtr<FJsonValue>> ListCallableFunctions(
		const UObject* Target,
		const FUnrealMCPJsonFieldSet* Fields = nullptr);
	static bool InvokeObjectFunction(
		UObject* Target,
		const FString& FunctionName,
		const TSharedPtr<FJsonObject>& Args,
		TSharedPtr<FJsonValue>& OutReturn,
		TSharedPtr<FJsonObject>& OutOutputs,
		FString& OutCode,
		FString& OutError,
		FString* OutResolvedName = nullptr,
		TArray<FString>* OutCandidates = nullptr,
		TSharedPtr<FJsonObject>* OutDetails = nullptr);

	static FFrameNumber SecondsToFrame(const UMovieScene* MovieScene, double Seconds);
	static double FrameToSeconds(const UMovieScene* MovieScene, FFrameNumber Frame);
	static void ReadInclusiveRange(const UMovieScene* MovieScene, const TRange<FFrameNumber>& Range, double& OutStart, double& OutEnd);
	static void ReadPlaybackRange(const UMovieScene* MovieScene, double& OutStart, double& OutEnd);
	static FUnrealMCPStatus ValidateInclusiveRange(const UMovieScene* MovieScene, double Start, double End);
	static void SetInclusivePlaybackRange(UMovieScene* MovieScene, double Start, double End);
	static FUnrealMCPStatus ParseInterp(const TSharedPtr<FJsonObject>& Params, EUnrealMCPKeyInterp& OutInterp, bool* bSpecified = nullptr);
	static FUnrealMCPStatus ParseTimedKeys(const UMovieScene* MovieScene, const TSharedPtr<FJsonObject>& Params, TArray<FUnrealMCPTimedKey>& OutKeys);
	static void ReplaceFloatChannel(FMovieSceneFloatChannel& Channel, const TArray<FFrameNumber>& Frames, const TArray<float>& Values, EUnrealMCPKeyInterp Interp);
	static FUnrealMCPStatus ReplaceFloatChannelFromKeys(FMovieSceneFloatChannel& Channel, const TArray<FFrameNumber>& Frames, const TArray<float>& Values, const TArray<TSharedPtr<FJsonObject>>& KeyObjects, EUnrealMCPKeyInterp DefaultInterp);
	static void AppendFloatTangentJson(const FMovieSceneFloatValue& Value, const TSharedPtr<FJsonObject>& Object);
	static TSharedPtr<FJsonObject> MakeTimeKey(const UMovieScene* MovieScene, FFrameNumber Frame);
	static TArray<TSharedPtr<FJsonValue>> FloatChannelKeysToJson(const UMovieScene* MovieScene, const FMovieSceneFloatChannel& Channel);
	static TArray<TSharedPtr<FJsonValue>> FloatChannelKeysToJsonWithTangents(const UMovieScene* MovieScene, const FMovieSceneFloatChannel& Channel);
	static bool TryAppendFloatTangentAtFrame(const FMovieSceneFloatChannel& Channel, FFrameNumber Frame, const TSharedPtr<FJsonObject>& Object);
	static void ExpandSection(UMovieSceneSection* Section, UMovieScene* MovieScene, const TArray<FFrameNumber>& Frames);

	static FUnrealMCPTextureSettings ReadTextureSettings(const UTexture* Texture);
	static void ApplyTextureSettings(UTexture* Texture, const FUnrealMCPTextureSettings& Settings);
	static bool TextureSettingsEqual(const FUnrealMCPTextureSettings& A, const FUnrealMCPTextureSettings& B);
	static void AppendTextureSettingsJson(const FUnrealMCPTextureSettings& Settings, const TSharedPtr<FJsonObject>& Payload);
	static bool BuildTextureSettings(
		const UTexture* Texture,
		const TSharedPtr<FJsonObject>& Params,
		FUnrealMCPTextureSettings& OutDesired,
		bool& bAny,
		FString& OutCode,
		FString& OutError);
	static bool ReadTextureAddress(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, int32& OutValue, FString& OutError);
	static FString TextureAddressToString(int32 Value);
	static bool ReadTextureFilter(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, int32& OutValue, FString& OutError);
	static FString TextureFilterToString(int32 Value);
	static FUnrealMCPTextureSource ReadTextureSource(const UTexture* Texture);
	static void AppendTextureSourceJson(const FUnrealMCPTextureSource& Source, const TSharedPtr<FJsonObject>& Payload, bool bIncludeSliceCount);
	static TArray<FString> TextureSourceFiles(const UTexture* Texture);
	static TArray<TSharedPtr<FJsonValue>> StringArrayToJson(const TArray<FString>& Values);
	static FString PixelFormatToString(int32 Format);
	static TSharedPtr<FJsonObject> ByteColorToJson(const FColor& Color);
	static int32 NormalizeMaxTextureSize(const UTexture* Texture, int32 Size);
	static FString ResolveExistingFile(const FString& File, FString& OutError);
	static bool MatchesExtension(const FString& Extension, const TCHAR* const* Extensions, int32 Count);
	static bool ReadTextureColorSpace(const TSharedPtr<FJsonObject>& Params, int32& OutMode, FString& OutError);
	static UObject* ImportTextureObject(
		UPackage* Package,
		const FString& AssetName,
		const FString& FullFile,
		UClass* Class,
		int32 ColorSpaceMode,
		bool& bCanceled,
		FString& OutError);
	static void DiscardPackageAssets(UPackage* Package);
	static bool ReimportTexture(
		UTexture* Texture,
		const TSharedPtr<FJsonObject>& Params,
		TFunctionRef<bool(const FString& Extension)> IsSupported,
		FString& OutCode,
		FString& OutError);

	static TSharedPtr<FJsonObject> RichCurveKeyToJson(const FRichCurveKey& Key);
	static bool ParseRichCurveKey(const TSharedPtr<FJsonObject>& Object, FRichCurveKey& OutKey, FString& OutError);
	static FString RichCurveInterpToString(ERichCurveInterpMode Value);
	static FString RichCurveExtrapolationToString(ERichCurveExtrapolation Value);
	static bool ReadRichCurveInterpField(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		ERichCurveInterpMode DefaultValue,
		ERichCurveInterpMode& OutValue,
		FString& OutError);
	static bool ReadRichCurveExtrapolationField(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		ERichCurveExtrapolation DefaultValue,
		ERichCurveExtrapolation& OutValue,
		FString& OutError);

	static FString MakeErrorJson(const FString& Id, const FString& Code, const FString& Message, const TSharedPtr<FJsonObject>& Details = nullptr);
	static FString MakeOkJson(const FString& Id, const TSharedPtr<FJsonObject>& Result);

	static bool ParseSplinePointType(const FString& Name, ESplinePointType::Type& OutType);
	static FString SplinePointTypeToString(ESplinePointType::Type Type);
	static bool ParseCollisionEnabled(const FString& Name, ECollisionEnabled::Type& OutEnabled);
	static FString CollisionEnabledToString(ECollisionEnabled::Type Enabled);
	static bool ParseCollisionChannel(const FString& Name, ECollisionChannel& OutChannel);
	static bool ParseCollisionResponse(const FString& Name, ECollisionResponse& OutResponse);
	static FString CollisionResponseToString(ECollisionResponse Response);

	static bool ReadCaptureMaxEdge(const TSharedPtr<FJsonObject>& Params, int32& OutMaxEdge, FString& OutError);
	static FUnrealMCPResult PixelsToPngResult(TArray<FColor>& Pixels, int32 Width, int32 Height, int32 MaxEdge, bool bForceOpaque);
	static FUnrealMCPResult CaptureViewport(class FViewport* Viewport, int32 MaxEdge, const FIntRect& CropRect = FIntRect(0, 0, -1, -1));
	static FUnrealMCPResult CaptureWidget(const TSharedRef<class SWidget>& Widget, int32 MaxEdge);
	static FUnrealMCPResult CaptureWidgetCrop(
		const TSharedRef<class SWidget>& Widget,
		const FIntRect& LocalCrop,
		int32 MaxEdge);

	// ---- Transform, animation and entity introspection ----
	static USkeletalMeshComponent* FindSkeletalMeshComponent(AActor* Actor, const FString& ComponentName, FString& OutError);
	static TSharedPtr<FJsonObject> TransformReportToJson(
		UObject* Target,
		AActor* Actor,
		bool bIncludeComponents,
		bool bIncludeBones,
		bool bIncludeAnim,
		const FString& BoneFilter,
		int32 MaxBones,
		int32 Offset = 0,
		int32 Limit = 0);
	static TSharedPtr<FJsonObject> AnimInfoToJson(USkeletalMeshComponent* Mesh);
	static TSharedPtr<FJsonObject> EntityInfoToJson(AActor* Actor);
	static FUnrealMCPResult SearchActorsByProperty(
		UWorld* World,
		const TSharedPtr<FJsonObject>& Params,
		int32 PieInstance = INDEX_NONE);
	static FString AnimationModeToString(uint8 Mode);

	// ---- Offscreen preview capture ----
	static FUnrealMCPResult CaptureSkeletalPreview(
		class USkeletalMesh* Mesh,
		class UAnimationAsset* Animation,
		float Time,
		float Yaw,
		float Pitch,
		float DistanceScale,
		int32 MaxEdge);

private:
	static const TMap<FString, TArray<FString>>& MethodCatalog();
};
