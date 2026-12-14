// Shared declarations; definitions live in the .cpp files.
#pragma once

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

namespace _Utils
{
extern const int32 GMaxAssetTags;

extern FCriticalSection GCancelCS;

extern FString GCurrentRequestId;

extern FString GCancelTargetId;

extern bool GCancelLatch;

extern bool GCheckoutJournalActive;

FString NormalizePathSlashes(FString Path);

UObject* FindTypeByName(UClass* TypeClass, const FString& InName);

bool ReadOptionalNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key, double& InOut);

bool FieldNameMatchesProperty(const FProperty* Property, const FString& FieldName);

bool PropertyIsEditableData(const FProperty* Property);

FProperty* FindStructFieldForJsonKey(const UStruct* Struct, const FString& FieldName, FString& OutError);

bool ApplyJsonFieldsToMemory(
		const TSharedPtr<FJsonObject>& Json,
		const UStruct* Struct,
		void* Data,
		bool bRequireEditable,
		FString& OutError,
		TArray<FProperty*>* OutAppliedProperties,
		UObject* ImportOwner);

FUnrealMCPWidgetLookup WidgetLookup_NotFound(const FString& Name, UWidgetBlueprint* Context = nullptr);

FUnrealMCPWidgetLookup WidgetLookup_Resolve(UWidgetBlueprint* WidgetBlueprint, const FString& Name);

bool Utils_IsCallableFunction(const UFunction* Function);

FString Utils_PropertyTypeName(const FProperty* Property);

TSharedPtr<FJsonObject> Utils_FunctionToJson(const UFunction* Function, const FUnrealMCPJsonFieldSet* Fields = nullptr);

FString TextureSettings_ToSnake(const FString& In);

bool TextureSettings_EnumNameMatches(const FString& Text, const TCHAR* Canonical, const TCHAR* Prefix);

bool TextureSettings_GroupNameMatches(const FString& Text, const TCHAR* Canonical);

bool TextureSettings_NearlyEqual(float A, float B);

bool TextureSettings_PreventsSRGB(int32 Compression);

bool TextureSettings_ReadRangedFloat(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		bool bHasMin,
		double MinValue,
		bool bHasMax,
		double MaxValue,
		bool& bPresent,
		float& OutValue,
		FString& OutError);

bool TextureSettings_ReadColorChannel(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* FieldName,
		const TCHAR* Channel,
		bool& bSet,
		uint8& OutValue,
		FString& OutError);

bool TextureSettings_ReadPresentColor(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		const FColor& Current,
		bool& bPresent,
		FColor& OutColor,
		FString& OutError);

bool TextureSettings_ReadCoverageAxis(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* FieldName,
		const TCHAR* KeyA,
		const TCHAR* KeyB,
		bool& bSet,
		float& OutValue,
		FString& OutError);

bool TextureSettings_ReadPresentCoverage(
		const TSharedPtr<FJsonObject>& Params,
		const FVector4& Current,
		bool& bPresent,
		FVector4& OutValue,
		FString& OutError);

bool TextureSettings_ReadCompositeTexture(
		const UTexture* Texture,
		const TSharedPtr<FJsonObject>& Params,
		bool& bPresent,
		UTexture*& OutTexture,
		FString& OutCode,
		FString& OutError);

TSharedPtr<FJsonObject> TextureSettings_CoverageToJson(const FVector4& Value);

ERichCurveInterpMode UnrealMCP_DefaultInterp(EUnrealMCPKeyInterp Interp);

bool UnrealMCP_ParseFloatTangent(const TSharedPtr<FJsonObject>& Object, EUnrealMCPKeyInterp DefaultInterp, bool& bSpecified, ERichCurveInterpMode& OutInterp, ERichCurveTangentMode& OutTangentMode, FMovieSceneTangentData& OutTangent, FString& OutError);

extern const int32 Capture_DefaultMaxEdge;

extern const int32 Capture_MaxAllowedEdge;

extern const int32 Capture_MaxBase64Chars;

void Capture_ClampSize(int32& Width, int32& Height, int32 MaxEdge);

FString Utils_JsonObjectToText(const TSharedPtr<FJsonObject>& Object);

FString Utils_JsonValueToStructFieldText(const FProperty* Property, const TSharedPtr<FJsonValue>& Value);

bool Utils_StructJsonToImportText(const UScriptStruct* Struct, const FString& JsonText, FString& OutText);

FString Utils_JsonValueToStructFieldText(const FProperty* Property, const TSharedPtr<FJsonValue>& Value);

FString Utils_JsonObjectToText(const TSharedPtr<FJsonObject>& Object);

struct FCheckoutJournalEntry
	{
		FString Filename;
		TWeakObjectPtr<UPackage> Package;
		bool bWasDirty = false;
		bool bWasReadOnly = false;
	};

struct Utils_FunctionParamBuffer
	{
		UFunction* Function = nullptr;
		TArray<uint8> Storage;

		explicit Utils_FunctionParamBuffer(UFunction* InFunction)
			: Function(InFunction)
		{
			if (Function && Function->ParmsSize > 0)
			{
				Storage.AddZeroed(Function->ParmsSize);
				for (TFieldIterator<FProperty> It(Function, EFieldIteratorFlags::ExcludeSuper); It; ++It)
				{
					if (It->HasAnyPropertyFlags(CPF_Parm))
					{
						It->InitializeValue_InContainer(Storage.GetData());
					}
				}
			}
		}

		~Utils_FunctionParamBuffer()
		{
			if (!Function || Storage.Num() == 0)
			{
				return;
			}
			for (TFieldIterator<FProperty> It(Function, EFieldIteratorFlags::ExcludeSuper); It; ++It)
			{
				if (It->HasAnyPropertyFlags(CPF_Parm))
				{
					It->DestroyValue_InContainer(Storage.GetData());
				}
			}
		}

		void* GetData()
		{
			return Storage.Num() > 0 ? Storage.GetData() : nullptr;
		}
	};

struct TextureSettings_EnumEntry
	{
		const TCHAR* Name;
		int32 Value;
	};

struct TextureSettings_FactoryScope
	{
		UTextureFactory* Factory = nullptr;

		explicit TextureSettings_FactoryScope(ETextureSourceColorSpace ColorSpace)
		{
			Factory = NewObject<UTextureFactory>();
			if (Factory)
			{
				Factory->AddToRoot();
				Factory->bCreateMaterial = false;
				Factory->ColorSpaceMode = ColorSpace;
			}
		}

		~TextureSettings_FactoryScope()
		{
			if (Factory)
			{
				Factory->RemoveFromRoot();
			}
		}
	};

struct UnrealMCP_EnumEntry
	{
		const TCHAR* Name;
		int32 Value;
	};

template <int32 Count>
	FString TextureSettings_EnumValueToString(const TextureSettings_EnumEntry (&Table)[Count], int32 Value)
	{
		for (const TextureSettings_EnumEntry& Entry : Table)
		{
			if (Entry.Value == Value)
			{
				return Entry.Name;
			}
		}
		return FString();
	}

template <int32 Count>
	bool TextureSettings_FindEnum(const TextureSettings_EnumEntry (&Table)[Count], const TCHAR* Prefix, const FString& Text, int32& OutValue)
	{
		for (const TextureSettings_EnumEntry& Entry : Table)
		{
			if (TextureSettings_EnumNameMatches(Text, Entry.Name, Prefix))
			{
				OutValue = Entry.Value;
				return true;
			}
		}
		return false;
	}

template <int32 Count>
	bool TextureSettings_ReadEnumField(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		const TextureSettings_EnumEntry (&Table)[Count],
		const TCHAR* Prefix,
		bool& bPresent,
		int32& OutValue,
		FString& OutError)
	{
		bPresent = false;
		if (!Params.IsValid() || !Params->HasField(Key))
		{
			return true;
		}
		FString Text;
		if (!Params->TryGetStringField(Key, Text) || Text.IsEmpty())
		{
			OutError = FString::Printf(TEXT("%s must be a string"), Key);
			return false;
		}
		if (!TextureSettings_FindEnum(Table, Prefix, Text, OutValue))
		{
			OutError = FString::Printf(TEXT("Unknown %s '%s'"), Key, *Text);
			return false;
		}
		bPresent = true;
		return true;
	}

template <int32 Count>
	FString UnrealMCP_EnumToString(const UnrealMCP_EnumEntry (&Table)[Count], int32 Value)
	{
		for (const UnrealMCP_EnumEntry& Entry : Table)
		{
			if (Entry.Value == Value)
			{
				return Entry.Name;
			}
		}
		return FString();
	}

extern TArray<FCheckoutJournalEntry> GCheckoutJournal;

extern const TextureSettings_EnumEntry GCompression[15];

extern const TextureSettings_EnumEntry GCompressionQuality[7];

extern const TextureSettings_EnumEntry GFilter[5];

extern const TextureSettings_EnumEntry GAddress[4];

extern const TextureSettings_EnumEntry GMipGen[22];

extern const TextureSettings_EnumEntry GLODGroup[50];

extern const TextureSettings_EnumEntry GSourceFormat[10];

extern const TextureSettings_EnumEntry GPowerOfTwo[4];

extern const TextureSettings_EnumEntry GCompositeMode[6];

extern const TextureSettings_EnumEntry GLossyCompression[8];

extern const TextureSettings_EnumEntry GMipLoad[4];

extern const TextureSettings_EnumEntry GDownscaleOptions[15];

extern const TextureSettings_EnumEntry GColorSpace[4];

extern const UnrealMCP_EnumEntry GRichInterp[4];

extern const UnrealMCP_EnumEntry GRichTangent[4];

extern const UnrealMCP_EnumEntry GRichWeight[5];

extern const UnrealMCP_EnumEntry GRichExtrap[7];

bool UnrealMCP_ReadEnumField(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		const UnrealMCP_EnumEntry* Table,
		int32 Count,
		int32 DefaultValue,
		int32& OutValue,
		FString& OutError);
}
