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
#include "Utils/UnrealMCPUtilsShared.h"

namespace _Utils
{
bool TextureSettings_GroupNameMatches(const FString& Text, const TCHAR* Canonical){
		FString Name = Text;
		const TCHAR* Prefix = TEXT("TEXTUREGROUP_");
		if (Name.StartsWith(Prefix, ESearchCase::IgnoreCase))
		{
			Name.RightChopInline(FCString::Strlen(Prefix));
		}
		return Name.ToLower().Equals(Canonical);
	}

bool TextureSettings_NearlyEqual(float A, float B){
		return FMath::IsNearlyEqual(A, B);
	}

bool TextureSettings_PreventsSRGB(int32 Compression){
		switch (static_cast<TextureCompressionSettings>(Compression))
		{
		case TC_Alpha:
		case TC_Normalmap:
		case TC_Masks:
		case TC_HDR:
		case TC_HDR_Compressed:
		case TC_HalfFloat:
			return true;
		default:
			return false;
		}
	}

bool TextureSettings_ReadRangedFloat(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		bool bHasMin,
		double MinValue,
		bool bHasMax,
		double MaxValue,
		bool& bPresent,
		float& OutValue,
		FString& OutError){
		double Number = 0.0;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Params, Key, bPresent, Number, OutError))
		{
			return false;
		}
		if (!bPresent)
		{
			return true;
		}
		if ((bHasMin && Number < MinValue) || (bHasMax && Number > MaxValue))
		{
			if (bHasMin && bHasMax)
			{
				OutError = FString::Printf(TEXT("%s must be a number from %s to %s"), Key, *LexToString(MinValue), *LexToString(MaxValue));
			}
			else if (bHasMin)
			{
				OutError = FString::Printf(TEXT("%s must be a number >= %s"), Key, *LexToString(MinValue));
			}
			else
			{
				OutError = FString::Printf(TEXT("%s must be a number <= %s"), Key, *LexToString(MaxValue));
			}
			return false;
		}
		OutValue = static_cast<float>(Number);
		return true;
	}

bool TextureSettings_ReadColorChannel(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* FieldName,
		const TCHAR* Channel,
		bool& bSet,
		uint8& OutValue,
		FString& OutError){
		bSet = false;
		if (!Object.IsValid() || !Object->HasField(Channel))
		{
			return true;
		}
		double Number = 0.0;
		if (!Object->TryGetNumberField(Channel, Number) || !FMath::IsFinite(Number))
		{
			OutError = FString::Printf(TEXT("%s.%s must be an integer from 0 to 255"), FieldName, Channel);
			return false;
		}
		const double Rounded = FMath::RoundToDouble(Number);
		if (!FMath::IsNearlyEqual(Number, Rounded) || Rounded < 0.0 || Rounded > 255.0)
		{
			OutError = FString::Printf(TEXT("%s.%s must be an integer from 0 to 255"), FieldName, Channel);
			return false;
		}
		OutValue = static_cast<uint8>(Rounded);
		bSet = true;
		return true;
	}

bool TextureSettings_ReadPresentColor(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		const FColor& Current,
		bool& bPresent,
		FColor& OutColor,
		FString& OutError){
		bPresent = false;
		OutColor = Current;
		if (!Params.IsValid() || !Params->HasField(Key))
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
		if (!Params->TryGetObjectField(Key, ObjectPtr) || !ObjectPtr || !ObjectPtr->IsValid())
		{
			OutError = FString::Printf(TEXT("%s must be an object"), Key);
			return false;
		}
		bool bRed = false;
		bool bGreen = false;
		bool bBlue = false;
		bool bAlpha = false;
		uint8 Red = Current.R;
		uint8 Green = Current.G;
		uint8 Blue = Current.B;
		uint8 Alpha = Current.A;
		if (!TextureSettings_ReadColorChannel(*ObjectPtr, Key, TEXT("r"), bRed, Red, OutError)
			|| !TextureSettings_ReadColorChannel(*ObjectPtr, Key, TEXT("g"), bGreen, Green, OutError)
			|| !TextureSettings_ReadColorChannel(*ObjectPtr, Key, TEXT("b"), bBlue, Blue, OutError)
			|| !TextureSettings_ReadColorChannel(*ObjectPtr, Key, TEXT("a"), bAlpha, Alpha, OutError))
		{
			return false;
		}
		if (!bRed && !bGreen && !bBlue && !bAlpha)
		{
			OutError = FString::Printf(TEXT("%s requires at least one of r, g, b, a"), Key);
			return false;
		}
		OutColor = FColor(Red, Green, Blue, Alpha);
		bPresent = true;
		return true;
	}

bool TextureSettings_ReadCoverageAxis(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* FieldName,
		const TCHAR* KeyA,
		const TCHAR* KeyB,
		bool& bSet,
		float& OutValue,
		FString& OutError){
		const bool bHasA = Object.IsValid() && Object->HasField(KeyA);
		const bool bHasB = Object.IsValid() && Object->HasField(KeyB);
		bSet = bHasA || bHasB;
		if (!bSet)
		{
			return true;
		}
		auto ReadChannel = [&](const TCHAR* Channel, double& OutNumber) -> bool
		{
			double Number = 0.0;
			if (!Object->TryGetNumberField(Channel, Number) || !FMath::IsFinite(Number) || Number < 0.0 || Number > 1.0)
			{
				OutError = FString::Printf(TEXT("%s.%s must be a number from 0 to 1"), FieldName, Channel);
				return false;
			}
			OutNumber = Number;
			return true;
		};
		double ValueA = 0.0;
		double ValueB = 0.0;
		if ((bHasA && !ReadChannel(KeyA, ValueA)) || (bHasB && !ReadChannel(KeyB, ValueB)))
		{
			return false;
		}
		if (bHasA && bHasB && !FMath::IsNearlyEqual(ValueA, ValueB))
		{
			OutError = FString::Printf(TEXT("%s.%s and %s.%s must match"), FieldName, KeyA, FieldName, KeyB);
			return false;
		}
		OutValue = static_cast<float>(bHasA ? ValueA : ValueB);
		return true;
	}

bool TextureSettings_ReadPresentCoverage(
		const TSharedPtr<FJsonObject>& Params,
		const FVector4& Current,
		bool& bPresent,
		FVector4& OutValue,
		FString& OutError){
		bPresent = false;
		OutValue = Current;
		const TCHAR* Key = TEXT("alpha_coverage_thresholds");
		if (!Params.IsValid() || !Params->HasField(Key))
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
		if (!Params->TryGetObjectField(Key, ObjectPtr) || !ObjectPtr || !ObjectPtr->IsValid())
		{
			OutError = TEXT("alpha_coverage_thresholds must be an object");
			return false;
		}
		bool bRed = false;
		bool bGreen = false;
		bool bBlue = false;
		bool bAlpha = false;
		float X = Current.X;
		float Y = Current.Y;
		float Z = Current.Z;
		float W = Current.W;
		if (!TextureSettings_ReadCoverageAxis(*ObjectPtr, Key, TEXT("r"), TEXT("x"), bRed, X, OutError)
			|| !TextureSettings_ReadCoverageAxis(*ObjectPtr, Key, TEXT("g"), TEXT("y"), bGreen, Y, OutError)
			|| !TextureSettings_ReadCoverageAxis(*ObjectPtr, Key, TEXT("b"), TEXT("z"), bBlue, Z, OutError)
			|| !TextureSettings_ReadCoverageAxis(*ObjectPtr, Key, TEXT("a"), TEXT("w"), bAlpha, W, OutError))
		{
			return false;
		}
		if (!bRed && !bGreen && !bBlue && !bAlpha)
		{
			OutError = TEXT("alpha_coverage_thresholds requires at least one channel");
			return false;
		}
		OutValue = FVector4(X, Y, Z, W);
		bPresent = true;
		return true;
	}

bool TextureSettings_ReadCompositeTexture(
		const UTexture* Texture,
		const TSharedPtr<FJsonObject>& Params,
		bool& bPresent,
		UTexture*& OutTexture,
		FString& OutCode,
		FString& OutError){
		bPresent = false;
		OutTexture = Texture->CompositeTexture;
		if (!Params.IsValid() || !Params->HasField(TEXT("composite_texture")))
		{
			return true;
		}
		FString Path;
		if (!Params->TryGetStringField(TEXT("composite_texture"), Path))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("composite_texture must be a string");
			return false;
		}
		bPresent = true;
		if (Path.IsEmpty())
		{
			OutTexture = nullptr;
			return true;
		}
		FString LoadError;
		UObject* Object = FUnrealMCPUtils::LoadAsset(Path, LoadError);
		UTexture* Composite = Cast<UTexture>(Object);
		if (!Composite)
		{
			OutCode = TEXT("TextureNotFound");
			OutError = Object
				? FString::Printf(TEXT("Asset '%s' is not a Texture"), *Path)
				: FString::Printf(TEXT("Texture '%s' was not found"), *Path);
			return false;
		}
		if (Composite == Texture)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("composite_texture cannot be the texture itself");
			return false;
		}
		OutTexture = Composite;
		OutCode.Reset();
		return true;
	}

TSharedPtr<FJsonObject> TextureSettings_CoverageToJson(const FVector4& Value){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("r"), Value.X);
		Json->SetNumberField(TEXT("g"), Value.Y);
		Json->SetNumberField(TEXT("b"), Value.Z);
		Json->SetNumberField(TEXT("a"), Value.W);
		return Json;
	}

const UnrealMCP_EnumEntry GRichInterp[] = {
		{TEXT("linear"), RCIM_Linear},
		{TEXT("constant"), RCIM_Constant},
		{TEXT("cubic"), RCIM_Cubic},
	};

const UnrealMCP_EnumEntry GRichTangent[] = {
		{TEXT("auto"), RCTM_Auto},
		{TEXT("user"), RCTM_User},
		{TEXT("break"), RCTM_Break},
	};

const UnrealMCP_EnumEntry GRichWeight[] = {
		{TEXT("none"), RCTWM_WeightedNone},
		{TEXT("arrive"), RCTWM_WeightedArrive},
		{TEXT("leave"), RCTWM_WeightedLeave},
		{TEXT("both"), RCTWM_WeightedBoth},
	};

const UnrealMCP_EnumEntry GRichExtrap[] = {
		{TEXT("constant"), RCCE_Constant},
		{TEXT("linear"), RCCE_Linear},
		{TEXT("cycle"), RCCE_Cycle},
		{TEXT("cycle_with_offset"), RCCE_CycleWithOffset},
		{TEXT("oscillate"), RCCE_Oscillate},
		{TEXT("none"), RCCE_None},
	};

bool UnrealMCP_ReadEnumField(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		const UnrealMCP_EnumEntry* Table,
		int32 Count,
		int32 DefaultValue,
		int32& OutValue,
		FString& OutError){
		OutValue = DefaultValue;
		if (!Object.IsValid() || !Object->HasField(Key))
		{
			return true;
		}
		FString Text;
		if (!Object->TryGetStringField(Key, Text) || Text.IsEmpty())
		{
			OutError = FString::Printf(TEXT("%s must be a string"), Key);
			return false;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Text.Equals(Table[Index].Name, ESearchCase::IgnoreCase))
			{
				OutValue = Table[Index].Value;
				return true;
			}
		}
		OutError = FString::Printf(TEXT("Unknown %s '%s'"), Key, *Text);
		return false;
	}

ERichCurveInterpMode UnrealMCP_DefaultInterp(EUnrealMCPKeyInterp Interp){
		switch (Interp)
		{
		case EUnrealMCPKeyInterp::Linear:
			return RCIM_Linear;
		case EUnrealMCPKeyInterp::Constant:
			return RCIM_Constant;
		default:
			return RCIM_Cubic;
		}
	}

bool UnrealMCP_ParseFloatTangent(const TSharedPtr<FJsonObject>& Object, EUnrealMCPKeyInterp DefaultInterp, bool& bSpecified, ERichCurveInterpMode& OutInterp, ERichCurveTangentMode& OutTangentMode, FMovieSceneTangentData& OutTangent, FString& OutError){
		bSpecified = false;
		OutInterp = UnrealMCP_DefaultInterp(DefaultInterp);
		OutTangentMode = RCTM_Auto;
		OutTangent = FMovieSceneTangentData();
		if (!Object.IsValid())
		{
			return true;
		}
		const bool bHasInterp = Object->HasField(TEXT("interp"));
		const bool bHasTangentMode = Object->HasField(TEXT("tangent_mode"));
		const bool bHasArrive = Object->HasField(TEXT("arrive_tangent"));
		const bool bHasLeave = Object->HasField(TEXT("leave_tangent"));
		const bool bHasWeight = Object->HasField(TEXT("tangent_weight"));
		const bool bHasArriveWeight = Object->HasField(TEXT("arrive_weight"));
		const bool bHasLeaveWeight = Object->HasField(TEXT("leave_weight"));
		bSpecified = bHasInterp || bHasTangentMode || bHasArrive || bHasLeave || bHasWeight || bHasArriveWeight || bHasLeaveWeight;
		if (!bSpecified)
		{
			return true;
		}
		const int32 DefaultTangentMode = (bHasArrive || bHasLeave || bHasWeight || bHasArriveWeight || bHasLeaveWeight) && !bHasTangentMode ? RCTM_User : RCTM_Auto;
		int32 Interp = OutInterp;
		int32 TangentMode = DefaultTangentMode;
		int32 Weight = RCTWM_WeightedNone;
		if (!UnrealMCP_ReadEnumField(Object, TEXT("interp"), GRichInterp, UE_ARRAY_COUNT(GRichInterp), Interp, Interp, OutError)
			|| !UnrealMCP_ReadEnumField(Object, TEXT("tangent_mode"), GRichTangent, UE_ARRAY_COUNT(GRichTangent), DefaultTangentMode, TangentMode, OutError)
			|| !UnrealMCP_ReadEnumField(Object, TEXT("tangent_weight"), GRichWeight, UE_ARRAY_COUNT(GRichWeight), RCTWM_WeightedNone, Weight, OutError))
		{
			return false;
		}
		double Arrive = 0.0;
		double Leave = 0.0;
		double ArriveWeight = 0.0;
		double LeaveWeight = 0.0;
		bool bPresent = false;
		if (!FUnrealMCPUtils::ReadNumber(Object, TEXT("arrive_tangent"), false, bPresent, Arrive, OutError)
			|| !FUnrealMCPUtils::ReadNumber(Object, TEXT("leave_tangent"), false, bPresent, Leave, OutError)
			|| !FUnrealMCPUtils::ReadNumber(Object, TEXT("arrive_weight"), false, bPresent, ArriveWeight, OutError)
			|| !FUnrealMCPUtils::ReadNumber(Object, TEXT("leave_weight"), false, bPresent, LeaveWeight, OutError))
		{
			return false;
		}
		OutInterp = static_cast<ERichCurveInterpMode>(Interp);
		OutTangentMode = static_cast<ERichCurveTangentMode>(TangentMode);
		OutTangent.ArriveTangent = static_cast<float>(Arrive);
		OutTangent.LeaveTangent = static_cast<float>(Leave);
		OutTangent.ArriveTangentWeight = static_cast<float>(ArriveWeight);
		OutTangent.LeaveTangentWeight = static_cast<float>(LeaveWeight);
		OutTangent.TangentWeightMode = static_cast<ERichCurveTangentWeightMode>(Weight);
		return true;
	}

const int32 Capture_DefaultMaxEdge = 2048;

const int32 Capture_MaxAllowedEdge = 4096;

const int32 Capture_MaxBase64Chars = 12 * 1024 * 1024;

void Capture_ClampSize(int32& Width, int32& Height, int32 MaxEdge){
		const int32 Longest = FMath::Max(Width, Height);
		if (Longest <= MaxEdge || Longest <= 0)
		{
			return;
		}
		const double Scale = static_cast<double>(MaxEdge) / static_cast<double>(Longest);
		Width = FMath::Max(1, FMath::RoundToInt(static_cast<double>(Width) * Scale));
		Height = FMath::Max(1, FMath::RoundToInt(static_cast<double>(Height) * Scale));
		if (Width > MaxEdge)
		{
			Width = MaxEdge;
		}
		if (Height > MaxEdge)
		{
			Height = MaxEdge;
		}
	}
}

bool FUnrealMCPUtils::ReadCaptureMaxEdge(const TSharedPtr<FJsonObject>& Params, int32& OutMaxEdge, FString& OutError)
{
	bool bPresent = false;
	int32 Value = _Utils::Capture_DefaultMaxEdge;
	if (!TryReadPresentInt(Params, TEXT("max_edge"), bPresent, Value, OutError))
	{
		return false;
	}
	if (!bPresent)
	{
		OutMaxEdge = _Utils::Capture_DefaultMaxEdge;
		return true;
	}
	if (Value < 1 || Value > _Utils::Capture_MaxAllowedEdge)
	{
		OutError = TEXT("max_edge must be from 1 to 4096");
		return false;
	}
	OutMaxEdge = Value;
	return true;
}

FUnrealMCPResult FUnrealMCPUtils::PixelsToPngResult(
	TArray<FColor>& Pixels,
	int32 Width,
	int32 Height,
	int32 MaxEdge,
	bool bForceOpaque)
{
	if (Width < 1 || Height < 1 || Pixels.Num() < Width * Height)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Captured image is empty"));
	}
	if (bForceOpaque)
	{
		const int32 Count = Width * Height;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Pixels[Index].A = 255;
		}
	}

	int32 OutWidth = Width;
	int32 OutHeight = Height;
	_Utils::Capture_ClampSize(OutWidth, OutHeight, MaxEdge);
	const FColor* Source = Pixels.GetData();
	TArray<FColor> Scaled;
	if (OutWidth != Width || OutHeight != Height)
	{
		FImageUtils::ImageResize(Width, Height, Pixels, OutWidth, OutHeight, Scaled, false, false);
		Source = Scaled.GetData();
	}

	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	const TSharedPtr<IImageWrapper> Wrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG);
	const int64 RawBytes = static_cast<int64>(OutWidth) * OutHeight * static_cast<int64>(sizeof(FColor));
	if (!Wrapper.IsValid() || !Wrapper->SetRaw(Source, RawBytes, OutWidth, OutHeight, ERGBFormat::BGRA, 8))
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Failed to encode PNG"));
	}
	const TArray64<uint8>& Compressed = Wrapper->GetCompressed(0);
	if (Compressed.Num() <= 0 || Compressed.Num() > MAX_uint32)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Failed to encode PNG"));
	}
	const int64 Base64Chars = (Compressed.Num() + 2) / 3 * 4;
	if (Base64Chars > _Utils::Capture_MaxBase64Chars)
	{
		return FUnrealMCPResult::Error(
			TEXT("ImageTooLarge"),
			TEXT("PNG is too large for one response. Pass a smaller max_edge"));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("png_base64"), FBase64::Encode(Compressed.GetData(), static_cast<uint32>(Compressed.Num())));
	Payload->SetNumberField(TEXT("width"), OutWidth);
	Payload->SetNumberField(TEXT("height"), OutHeight);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPUtils::CaptureWidget(const TSharedRef<SWidget>& Widget, int32 MaxEdge)
{
	if (!FApp::CanEverRender())
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Rendering is not available"));
	}
	if (!FSlateApplication::IsInitialized())
	{
		return FUnrealMCPResult::Error(TEXT("NoSlate"), TEXT("Slate application is not available"));
	}

	// Redraws the widget inside its window and reads the composited result back,
	// so Slate content (UMG, overlays) that is not part of the scene render target is included.
	TArray<FColor> Pixels;
	FIntVector Size(0, 0, 0);
	if (!FSlateApplication::Get().TakeScreenshot(Widget, Pixels, Size))
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Unable to capture the widget"));
	}
	if (Size.X < 1 || Size.Y < 1)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Captured image is empty"));
	}
	return PixelsToPngResult(Pixels, Size.X, Size.Y, MaxEdge, true);
}

FUnrealMCPResult FUnrealMCPUtils::CaptureWidgetCrop(
	const TSharedRef<SWidget>& Widget,
	const FIntRect& LocalCrop,
	int32 MaxEdge)
{
	if (!FApp::CanEverRender())
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Rendering is not available"));
	}
	if (!FSlateApplication::IsInitialized())
	{
		return FUnrealMCPResult::Error(TEXT("NoSlate"), TEXT("Slate application is not available"));
	}
	TArray<FColor> Pixels;
	FIntVector Size(0, 0, 0);
	if (!FSlateApplication::Get().TakeScreenshot(Widget, Pixels, Size))
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Unable to capture the widget"));
	}
	if (Size.X < 1 || Size.Y < 1)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Captured image is empty"));
	}
	const FVector2D LocalSize = Widget->GetCachedGeometry().GetLocalSize();
	if (LocalSize.X < 1.0 || LocalSize.Y < 1.0)
	{
		return FUnrealMCPResult::Error(
			TEXT("CaptureFailed"), TEXT("The captured widget has no local size"));
	}
	const double ScaleX = static_cast<double>(Size.X) / LocalSize.X;
	const double ScaleY = static_cast<double>(Size.Y) / LocalSize.Y;
	FIntRect Rect(
		FMath::RoundToInt(LocalCrop.Min.X * ScaleX),
		FMath::RoundToInt(LocalCrop.Min.Y * ScaleY),
		FMath::RoundToInt(LocalCrop.Max.X * ScaleX),
		FMath::RoundToInt(LocalCrop.Max.Y * ScaleY));
	Rect.Min.X = FMath::Clamp(Rect.Min.X, 0, Size.X);
	Rect.Min.Y = FMath::Clamp(Rect.Min.Y, 0, Size.Y);
	Rect.Max.X = FMath::Clamp(Rect.Max.X, 0, Size.X);
	Rect.Max.Y = FMath::Clamp(Rect.Max.Y, 0, Size.Y);
	if (Rect.Width() < 1 || Rect.Height() < 1)
	{
		return FUnrealMCPResult::Error(
			TEXT("WidgetOffscreen"), TEXT("The widget crop is outside the viewport"));
	}
	TArray<FColor> Cropped;
	Cropped.SetNumUninitialized(Rect.Width() * Rect.Height());
	for (int32 Row = 0; Row < Rect.Height(); ++Row)
	{
		const FColor* Source = Pixels.GetData() + (Rect.Min.Y + Row) * Size.X + Rect.Min.X;
		FMemory::Memcpy(
			Cropped.GetData() + Row * Rect.Width(),
			Source,
			Rect.Width() * sizeof(FColor));
	}
	return PixelsToPngResult(Cropped, Rect.Width(), Rect.Height(), MaxEdge, true);
}

FUnrealMCPResult FUnrealMCPUtils::CaptureViewport(FViewport* Viewport, int32 MaxEdge, const FIntRect& CropRect)
{
	if (!FApp::CanEverRender())
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Rendering is not available"));
	}
	if (!Viewport)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No viewport is available"));
	}
	const FIntPoint Size = Viewport->GetSizeXY();
	if (Size.X < 1 || Size.Y < 1)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("Viewport has no pixels"));
	}

	FIntRect Rect = CropRect;
	if (Rect.Width() <= 0 || Rect.Height() <= 0 || Rect.Min.X < 0 || Rect.Min.Y < 0 || Rect.Max.X > Size.X || Rect.Max.Y > Size.Y)
	{
		Rect = FIntRect(0, 0, Size.X, Size.Y);
	}

	Viewport->Draw();
	TArray<FColor> Pixels;
	Pixels.SetNumUninitialized(Rect.Width() * Rect.Height());
	if (!Viewport->ReadPixels(Pixels, FReadSurfaceDataFlags(), Rect) || Pixels.Num() < Rect.Width() * Rect.Height())
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Unable to read pixels from the viewport"));
	}
	return PixelsToPngResult(Pixels, Rect.Width(), Rect.Height(), MaxEdge, true);
}

USkeletalMeshComponent* FUnrealMCPUtils::FindSkeletalMeshComponent(AActor* Actor, const FString& ComponentName, FString& OutError)
{
	if (!Actor)
	{
		OutError = TEXT("Actor is null");
		return nullptr;
	}
	if (!ComponentName.IsEmpty())
	{
		if (UActorComponent* Component = FindActorComponent(Actor, ComponentName, OutError))
		{
			if (USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Component))
			{
				return Mesh;
			}
			OutError = FString::Printf(TEXT("Component '%s' is not a SkeletalMeshComponent"), *ComponentName);
			return nullptr;
		}
		return nullptr;
	}
	return Actor->FindComponentByClass<USkeletalMeshComponent>();
}

FString FUnrealMCPUtils::AnimationModeToString(uint8 Mode)
{
	switch (static_cast<EAnimationMode::Type>(Mode))
	{
	case EAnimationMode::AnimationSingleNode:
		return TEXT("single_node");
	case EAnimationMode::AnimationCustomMode:
		return TEXT("custom");
	default:
		return TEXT("blueprint");
	}
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::AnimInfoToJson(USkeletalMeshComponent* Mesh)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!Mesh)
	{
		return Json;
	}
	Json->SetStringField(TEXT("component"), Mesh->GetName());
	Json->SetStringField(TEXT("skeletal_mesh"), AssetPathOrEmpty(Mesh->SkeletalMesh));
	Json->SetStringField(TEXT("animation_mode"), AnimationModeToString(static_cast<uint8>(Mesh->GetAnimationMode())));
	Json->SetStringField(TEXT("anim_class"), Mesh->AnimClass ? Mesh->AnimClass->GetPathName() : FString());
	Json->SetBoolField(TEXT("playing"), Mesh->IsPlaying());
	Json->SetNumberField(TEXT("position"), Mesh->GetPosition());
	Json->SetNumberField(TEXT("play_rate"), Mesh->GetPlayRate());

	if (UAnimInstance* Instance = Mesh->GetAnimInstance())
	{
		TSharedPtr<FJsonObject> InstanceJson = MakeShared<FJsonObject>();
		InstanceJson->SetStringField(TEXT("name"), Instance->GetName());
		InstanceJson->SetStringField(TEXT("class"), Instance->GetClass()->GetPathName());
		Json->SetObjectField(TEXT("anim_instance"), InstanceJson);
	}
	else
	{
		Json->SetField(TEXT("anim_instance"), MakeShared<FJsonValueNull>());
	}

	TSharedPtr<FJsonObject> DataJson = MakeShared<FJsonObject>();
	DataJson->SetStringField(TEXT("anim_to_play"), AssetPathOrEmpty(Mesh->AnimationData.AnimToPlay));
	DataJson->SetBoolField(TEXT("saved_looping"), Mesh->AnimationData.bSavedLooping != 0);
	DataJson->SetBoolField(TEXT("saved_playing"), Mesh->AnimationData.bSavedPlaying != 0);
	DataJson->SetNumberField(TEXT("saved_position"), Mesh->AnimationData.SavedPosition);
	DataJson->SetNumberField(TEXT("saved_play_rate"), Mesh->AnimationData.SavedPlayRate);
	Json->SetObjectField(TEXT("animation_data"), DataJson);

	if (UAnimSingleNodeInstance* SingleNode = Mesh->GetSingleNodeInstance())
	{
		TSharedPtr<FJsonObject> SingleJson = MakeShared<FJsonObject>();
		SingleJson->SetStringField(TEXT("asset"), AssetPathOrEmpty(SingleNode->GetAnimationAsset()));
		SingleJson->SetBoolField(TEXT("playing"), SingleNode->IsPlaying());
		SingleJson->SetNumberField(TEXT("position"), Mesh->GetPosition());
		Json->SetObjectField(TEXT("single_node"), SingleJson);
	}

	const int32 NumBones = Mesh->GetNumBones();
	if (NumBones > 0)
	{
		const FName RootName = Mesh->GetBoneName(0);
		const FTransform Delta = Mesh->GetDeltaTransformFromRefPose(RootName, NAME_None);
		TSharedPtr<FJsonObject> RootJson = MakeShared<FJsonObject>();
		RootJson->SetStringField(TEXT("name"), RootName.ToString());
		RootJson->SetObjectField(TEXT("delta_from_ref_location"), VectorToJson(Delta.GetLocation()));
		RootJson->SetObjectField(TEXT("delta_from_ref_rotation"), RotatorToJson(Delta.Rotator()));
		RootJson->SetObjectField(TEXT("delta_from_ref_scale"), VectorToJson(Delta.GetScale3D()));
		Json->SetObjectField(TEXT("root_bone"), RootJson);
	}
	return Json;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::EntityInfoToJson(AActor* Actor)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!Actor)
	{
		return Json;
	}
	Json->SetStringField(TEXT("name"), Actor->GetName());
	Json->SetStringField(TEXT("class"), Actor->GetClass()->GetPathName());
	const AActor* ParentActor = Actor->GetAttachParentActor();
	Json->SetStringField(TEXT("parent"), ParentActor ? ParentActor->GetName() : FString());

	struct FEntityGetter
	{
		const TCHAR* Function;
		const TCHAR* Field;
	};
	static const FEntityGetter Getters[] = {
		{ TEXT("GetNpcId"), TEXT("npc_id") },
		{ TEXT("GetNpcCfgId"), TEXT("npc_cfg_id") },
		{ TEXT("GetPlaceId"), TEXT("place_id") },
		{ TEXT("GetPlaceType"), TEXT("place_type") },
		{ TEXT("GetFunctionalBuildingNpcPlaceType"), TEXT("functional_building_place_type") },
		{ TEXT("GetFunctionalBuildingNpcTransform"), TEXT("functional_building_transform") },
		{ TEXT("GetFunctionalBuildingNpcActivated"), TEXT("functional_building_activated") },
		{ TEXT("GetGameEntity"), TEXT("game_entity") },
		{ TEXT("GetLockState"), TEXT("lock_state") },
		{ TEXT("IsLocked"), TEXT("is_locked") },
		{ TEXT("IsUnlocked"), TEXT("is_unlocked") },
		{ TEXT("IsDead"), TEXT("is_dead") },
	};

	TSharedPtr<FJsonObject> Args = MakeShared<FJsonObject>();
	for (const FEntityGetter& Getter : Getters)
	{
		TSharedPtr<FJsonValue> ReturnValue;
		TSharedPtr<FJsonObject> Outputs;
		FString Code;
		FString Error;
		if (InvokeObjectFunction(Actor, Getter.Function, Args, ReturnValue, Outputs, Code, Error, nullptr) && ReturnValue.IsValid())
		{
			Json->SetField(Getter.Field, ReturnValue);
		}
	}
	return Json;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::TransformReportToJson(
	UObject* Target,
	AActor* Actor,
	bool bIncludeComponents,
	bool bIncludeBones,
	bool bIncludeAnim,
	const FString& BoneFilter,
	int32 MaxBones,
	int32 Offset,
	int32 Limit)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	if (Target)
	{
		Json->SetStringField(TEXT("target"), Target->GetName());
		Json->SetStringField(TEXT("target_class"), Target->GetClass()->GetPathName());
	}
	if (Actor)
	{
		Json->SetStringField(TEXT("actor"), Actor->GetName());
		Json->SetStringField(TEXT("actor_class"), Actor->GetClass()->GetPathName());
		Json->SetStringField(TEXT("level"), Actor->GetLevel() && Actor->GetLevel()->GetOutermost() ? Actor->GetLevel()->GetOutermost()->GetName() : FString());
		const AActor* ParentActor = Actor->GetAttachParentActor();
		Json->SetStringField(TEXT("attach_parent_actor"), ParentActor ? ParentActor->GetName() : FString());
		Json->SetObjectField(TEXT("actor_location"), VectorToJson(Actor->GetActorLocation()));
		Json->SetObjectField(TEXT("actor_rotation"), RotatorToJson(Actor->GetActorRotation()));
		Json->SetObjectField(TEXT("actor_scale"), VectorToJson(Actor->GetActorScale3D()));
		if (const USceneComponent* Root = Actor->GetRootComponent())
		{
			Json->SetStringField(TEXT("root_component"), Root->GetName());
		}
	}

	auto AppendSceneComponent = [](const USceneComponent* Component, TSharedPtr<FJsonObject>& Out)
	{
		const FTransform World = Component->GetComponentTransform();
		const FTransform Relative = Component->GetRelativeTransform();
		Out->SetStringField(TEXT("name"), Component->GetName());
		Out->SetStringField(TEXT("class"), Component->GetClass()->GetPathName());
		Out->SetStringField(TEXT("attach_parent"), Component->GetAttachParent() ? Component->GetAttachParent()->GetName() : FString());
		Out->SetStringField(TEXT("attach_socket"), Component->GetAttachSocketName().ToString());
		Out->SetObjectField(TEXT("relative_location"), VectorToJson(Relative.GetLocation()));
		Out->SetObjectField(TEXT("relative_rotation"), RotatorToJson(Relative.Rotator()));
		Out->SetObjectField(TEXT("relative_scale"), VectorToJson(Relative.GetScale3D()));
		Out->SetObjectField(TEXT("world_location"), VectorToJson(World.GetLocation()));
		Out->SetObjectField(TEXT("world_rotation"), RotatorToJson(World.Rotator()));
		Out->SetObjectField(TEXT("world_scale"), VectorToJson(World.GetScale3D()));
	};

	if (const USceneComponent* Scene = Cast<USceneComponent>(Target))
	{
		TSharedPtr<FJsonObject> TargetJson = MakeShared<FJsonObject>();
		AppendSceneComponent(Scene, TargetJson);
		Json->SetObjectField(TEXT("component"), TargetJson);
	}

	if (bIncludeComponents && Actor)
	{
		TInlineComponentArray<USceneComponent*> SceneComponents;
		Actor->GetComponents(SceneComponents);
		TArray<TSharedPtr<FJsonValue>> ComponentValues;
		for (const USceneComponent* Component : SceneComponents)
		{
			if (!IsValid(Component))
			{
				continue;
			}
			TSharedPtr<FJsonObject> ComponentJson = MakeShared<FJsonObject>();
			AppendSceneComponent(Component, ComponentJson);
			ComponentValues.Add(MakeShareable(new FJsonValueObject(ComponentJson)));
		}
		Json->SetArrayField(TEXT("components"), ComponentValues);
		Json->SetNumberField(TEXT("component_count"), ComponentValues.Num());
	}

	USkeletalMeshComponent* Mesh = Cast<USkeletalMeshComponent>(Target);
	if (!Mesh && (bIncludeBones || bIncludeAnim) && Actor)
	{
		FString MeshError;
		Mesh = FindSkeletalMeshComponent(Actor, FString(), MeshError);
	}

	if (Mesh)
	{
		Json->SetObjectField(TEXT("animation"), AnimInfoToJson(Mesh));
		if (bIncludeBones)
		{
			TArray<FString> Filters;
			BoneFilter.ParseIntoArray(Filters, TEXT(","), true);
			for (FString& Filter : Filters)
			{
				Filter.TrimStartAndEndInline();
			}

			const int32 NumBones = Mesh->GetNumBones();
			const int32 EffectiveOffset = FMath::Max(0, Offset);
			const int32 EffectiveLimit = Limit > 0
				? FMath::Clamp(Limit, 1, 5000)
				: FMath::Clamp(MaxBones <= 0 ? 200 : MaxBones, 1, 500);
			int32 MatchedTotal = 0;
			TArray<TSharedPtr<FJsonValue>> BoneValues;
			for (int32 Index = 0; Index < NumBones; ++Index)
			{
				const FName BoneName = Mesh->GetBoneName(Index);
				if (Filters.Num() > 0)
				{
					bool bMatched = false;
					for (const FString& Filter : Filters)
					{
						if (Filter.Contains(TEXT("*")) || Filter.Contains(TEXT("?")))
						{
							bMatched = BoneName.ToString().MatchesWildcard(Filter);
						}
						else
						{
							bMatched = BoneName.ToString().Equals(Filter, ESearchCase::IgnoreCase);
						}
						if (bMatched)
						{
							break;
						}
					}
					if (!bMatched)
					{
						continue;
					}
				}

				const int32 MatchedIndex = MatchedTotal++;
				if (MatchedIndex < EffectiveOffset || MatchedIndex >= EffectiveOffset + EffectiveLimit)
				{
					continue;
				}

				const FTransform World = Mesh->GetSocketTransform(BoneName, RTS_World);
				const FTransform ComponentSpace = Mesh->GetSocketTransform(BoneName, RTS_Component);
				const FTransform LocalSpace = Mesh->GetSocketTransform(BoneName, RTS_ParentBoneSpace);
				const FTransform Delta = Mesh->GetDeltaTransformFromRefPose(BoneName, NAME_None);
				TSharedPtr<FJsonObject> BoneJson = MakeShared<FJsonObject>();
				BoneJson->SetNumberField(TEXT("index"), Index);
				BoneJson->SetStringField(TEXT("name"), BoneName.ToString());
				BoneJson->SetStringField(TEXT("parent"), Mesh->GetParentBone(BoneName).ToString());
				BoneJson->SetObjectField(TEXT("world_location"), VectorToJson(World.GetLocation()));
				BoneJson->SetObjectField(TEXT("world_rotation"), RotatorToJson(World.Rotator()));
				BoneJson->SetObjectField(TEXT("component_location"), VectorToJson(ComponentSpace.GetLocation()));
				BoneJson->SetObjectField(TEXT("component_rotation"), RotatorToJson(ComponentSpace.Rotator()));
				BoneJson->SetObjectField(TEXT("local_location"), VectorToJson(LocalSpace.GetLocation()));
				BoneJson->SetObjectField(TEXT("local_rotation"), RotatorToJson(LocalSpace.Rotator()));
				BoneJson->SetObjectField(TEXT("delta_from_ref_location"), VectorToJson(Delta.GetLocation()));
				BoneJson->SetObjectField(TEXT("delta_from_ref_rotation"), RotatorToJson(Delta.Rotator()));
				BoneValues.Add(MakeShareable(new FJsonValueObject(BoneJson)));
			}
			Json->SetArrayField(TEXT("bones"), BoneValues);
			Json->SetNumberField(TEXT("bone_count"), NumBones);
			Json->SetNumberField(TEXT("bones_total"), MatchedTotal);
			Json->SetNumberField(TEXT("bones_offset"), FMath::Min(EffectiveOffset, MatchedTotal));
			Json->SetNumberField(TEXT("bones_limit"), EffectiveLimit);
			Json->SetNumberField(TEXT("bones_count"), BoneValues.Num());
			Json->SetBoolField(TEXT("bones_truncated"), EffectiveOffset + BoneValues.Num() < MatchedTotal);
		}
	}
	return Json;
}

FUnrealMCPResult FUnrealMCPUtils::CaptureSkeletalPreview(
	USkeletalMesh* Mesh,
	UAnimationAsset* Animation,
	float Time,
	float Yaw,
	float Pitch,
	float DistanceScale,
	int32 MaxEdge)
{
	if (!FApp::CanEverRender())
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Rendering is not available"));
	}
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Skeletal mesh is required"));
	}

	const int32 Size = FMath::Clamp(MaxEdge > 0 ? MaxEdge : 1024, 64, 2048);
	FPreviewScene PreviewScene(
		FPreviewScene::ConstructionValues()
			.AllowAudioPlayback(false)
			.ShouldSimulatePhysics(false)
			.SetTransactional(false)
			.SetCreateDefaultLighting(true)
			.SetLightBrightness(10.0f)
			.SetSkyBrightness(1.0f));

	USkeletalMeshComponent* MeshComponent = NewObject<USkeletalMeshComponent>(GetTransientPackage());
	MeshComponent->SetSkeletalMesh(Mesh);
	MeshComponent->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	PreviewScene.AddComponent(MeshComponent, FTransform::Identity);

	if (Animation)
	{
		MeshComponent->PlayAnimation(Animation, false);
		MeshComponent->SetPlayRate(0.0f);
		MeshComponent->SetPosition(FMath::Max(0.0f, Time), false);
		MeshComponent->TickAnimation(0.0f, false);
		MeshComponent->RefreshBoneTransforms();
	}

	MeshComponent->UpdateBounds();
	const FBoxSphereBounds Bounds = MeshComponent->Bounds;
	const FVector Target = Bounds.Origin;
	const float Radius = FMath::Max(10.0f, static_cast<float>(Bounds.SphereRadius));
	const FRotator ViewRotation(FMath::Clamp(Pitch, -89.0f, 89.0f), Yaw, 0.0f);
	const float Fov = 35.0f;
	const float FitDistance = Radius / FMath::Tan(FMath::DegreesToRadians(Fov * 0.5f));
	const float Scale = FMath::Clamp(DistanceScale <= 0.0f ? 1.15f : DistanceScale, 0.5f, 5.0f);
	const FVector CameraLocation = Target - ViewRotation.Vector() * (FitDistance * Scale);

	UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	RenderTarget->RenderTargetFormat = RTF_RGBA8;
	RenderTarget->ClearColor = FLinearColor(0.05f, 0.05f, 0.06f, 1.0f);
	RenderTarget->bAutoGenerateMips = false;
	RenderTarget->InitAutoFormat(Size, Size);
	RenderTarget->UpdateResourceImmediate(true);

	USceneCaptureComponent2D* Capture = NewObject<USceneCaptureComponent2D>(GetTransientPackage());
	Capture->TextureTarget = RenderTarget;
	Capture->CaptureSource = ESceneCaptureSource::SCS_FinalColorLDR;
	Capture->FOVAngle = Fov;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->PostProcessSettings.bOverride_AutoExposureMinBrightness = true;
	Capture->PostProcessSettings.bOverride_AutoExposureMaxBrightness = true;
	Capture->PostProcessSettings.AutoExposureMinBrightness = 1.0f;
	Capture->PostProcessSettings.AutoExposureMaxBrightness = 1.0f;
	PreviewScene.AddComponent(Capture, FTransform(ViewRotation, CameraLocation));
	Capture->CaptureScene();
	FlushRenderingCommands();

	FTextureRenderTargetResource* Resource = RenderTarget->GameThread_GetRenderTargetResource();
	if (!Resource)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Unable to read the preview render target"));
	}
	TArray<FColor> Pixels;
	FReadSurfaceDataFlags ReadFlags(RCM_UNorm);
	if (!Resource->ReadPixels(Pixels, ReadFlags) || Pixels.Num() < Size * Size)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureFailed"), TEXT("Unable to read preview pixels"));
	}
	FUnrealMCPResult Result = PixelsToPngResult(Pixels, Size, Size, MaxEdge, true);
	if (Result.bOk && Result.Payload.IsValid())
	{
		Result.Payload->SetNumberField(TEXT("width"), Size);
		Result.Payload->SetNumberField(TEXT("height"), Size);
		Result.Payload->SetStringField(TEXT("skeletal_mesh"), AssetPathOrEmpty(Mesh));
		if (Animation)
		{
			Result.Payload->SetStringField(TEXT("animation"), AssetPathOrEmpty(Animation));
			Result.Payload->SetNumberField(TEXT("time"), Time);
		}
	}
	return Result;
}

void FUnrealMCPUtils::AddWriteStateJson(
	const TSharedPtr<FJsonObject>& Payload,
	const UObject* Object,
	bool bSaveRequested,
	bool bSaved)
{
	if (!Payload.IsValid())
	{
		return;
	}
	const UPackage* Package = Object ? Object->GetOutermost() : nullptr;
	if (!Payload->HasField(TEXT("save_requested")))
	{
		Payload->SetBoolField(TEXT("save_requested"), bSaveRequested);
	}
	if (!Payload->HasField(TEXT("saved")))
	{
		Payload->SetBoolField(TEXT("saved"), bSaved);
	}
	if (!Payload->HasField(TEXT("dirty")))
	{
		Payload->SetBoolField(TEXT("dirty"), Package && Package->IsDirty());
	}
	if (!Payload->HasField(TEXT("package")) && Package)
	{
		Payload->SetStringField(TEXT("package"), Package->GetName());
	}
}

namespace _Utils
{
FString Utils_JsonObjectToText(const TSharedPtr<FJsonObject>& Object);

FString Utils_JsonValueToStructFieldText(const FProperty* Property, const TSharedPtr<FJsonValue>& Value);

bool Utils_StructJsonToImportText(const UScriptStruct* Struct, const FString& JsonText, FString& OutText){
		OutText.Reset();
		if (!Struct || !JsonText.StartsWith(TEXT("{")))
		{
			return false;
		}
		TSharedPtr<FJsonObject> JsonObject;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
		if (!FJsonSerializer::Deserialize(Reader, JsonObject) || !JsonObject.IsValid())
		{
			return false;
		}

		TArray<FString> Parts;
		for (const auto& Pair : JsonObject->Values)
		{
			if (!Pair.Value.IsValid())
			{
				continue;
			}
			const FProperty* Field = Struct->FindPropertyByName(FName(*Pair.Key));
			if (!Field)
			{
				for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
				{
					if ((*It)->GetName().Equals(Pair.Key, ESearchCase::IgnoreCase))
					{
						Field = *It;
						break;
					}
				}
			}
			if (!Field)
			{
				continue;
			}
			const FString FieldText = Utils_JsonValueToStructFieldText(Field, Pair.Value);
			if (!FieldText.IsEmpty())
			{
				Parts.Add(FString::Printf(TEXT("%s=%s"), *Field->GetName(), *FieldText));
			}
		}
		if (Parts.Num() == 0)
		{
			return false;
		}
		OutText = FString::Printf(TEXT("(%s)"), *FString::Join(Parts, TEXT(",")));
		return true;
	}

FString Utils_JsonValueToStructFieldText(const FProperty* Property, const TSharedPtr<FJsonValue>& Value){
		if (!Property || !Value.IsValid())
		{
			return FString();
		}
		if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			if (Value->Type == EJson::Object)
			{
				FString Nested;
				if (Utils_StructJsonToImportText(StructProperty->Struct, Utils_JsonObjectToText(Value->AsObject()), Nested))
				{
					return Nested;
				}
			}
			return FString();
		}
		switch (Value->Type)
		{
		case EJson::Number:
			if (Property->IsA<FIntProperty>() || Property->IsA<FInt64Property>() || Property->IsA<FByteProperty>())
			{
				return FString::Printf(TEXT("%d"), FMath::RoundToInt(Value->AsNumber()));
			}
			return FString::Printf(TEXT("%.6f"), Value->AsNumber());
		case EJson::Boolean:
			return Value->AsBool() ? TEXT("True") : TEXT("False");
		case EJson::String:
			return FString::Printf(TEXT("\"%s\""), *Value->AsString());
		default:
			return FString();
		}
	}

FString Utils_JsonObjectToText(const TSharedPtr<FJsonObject>& Object){
		if (!Object.IsValid())
		{
			return FString();
		}
		FString Out;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Object.ToSharedRef(), Writer);
		return Out;
	}
}

FUnrealMCPResult FUnrealMCPUtils::SearchActorsByProperty(
	UWorld* World,
	const TSharedPtr<FJsonObject>& Params,
	int32 PieInstance)
{
	if (!World)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditorWorld"), TEXT("No world is available"));
	}
	TArray<TPair<FString, TSharedPtr<FJsonValue>>> Filters;
	FString FilterError;
	if (!ReadPropertyFilters(Params, Filters, FilterError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FilterError);
	}
	const FString Property = Filters[0].Key;
	EUnrealMCPMatchMode MatchMode = EUnrealMCPMatchMode::Eq;
	if (!ParseMatchMode(GetStringParam(Params, TEXT("match"), TEXT("eq")), MatchMode))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("match must be eq, contains, or regex"));
	}
	const FString ClassName = GetStringParam(Params, TEXT("class_name")).TrimStartAndEnd();
	const FString NameFilter = GetStringParam(Params, TEXT("name")).TrimStartAndEnd();
	if (Property.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("property is required"));
	}
	int32 Offset = 0;
	int32 RawLimit = 20;
	FUnrealMCPResult PageError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 20, 200, Offset, RawLimit, PageError))
	{
		return PageError;
	}
	if (Offset < 0)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("offset"));
		Details->SetNumberField(TEXT("min"), 0);
		Details->SetNumberField(TEXT("got"), Offset);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("offset must be >= 0"), Details);
	}
	if (RawLimit < 0 || RawLimit > 200)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("limit"));
		Details->SetNumberField(TEXT("min"), 0);
		Details->SetNumberField(TEXT("max"), 200);
		Details->SetNumberField(TEXT("got"), RawLimit);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("limit must be from 0 to 200"), Details);
	}
	const int32 Limit = RawLimit == 0 ? 200 : RawLimit;
	int32 MaxActors = 500;
	double MaxSeconds = 15.0;
	FUnrealMCPResult RangeError;
	if (!ReadIntRange(Params, TEXT("max_actors"), 500, 1, 5000, MaxActors, RangeError)
		|| !ReadNumberRange(Params, TEXT("max_seconds"), 15.0, 0.1, 120.0, MaxSeconds, RangeError))
	{
		return RangeError;
	}
	const bool bCaseSensitive = GetBoolParam(Params, TEXT("case_sensitive"), false);
	const double Started = FPlatformTime::Seconds();
	const double Deadline = Started + MaxSeconds;
	const ESearchCase::Type SearchCase = bCaseSensitive ? ESearchCase::CaseSensitive : ESearchCase::IgnoreCase;

	UClass* FilterClass = nullptr;
	if (!ClassName.IsEmpty())
	{
		FString ClassError;
		FilterClass = ResolveClass(ClassName, ClassError);
		if (!FilterClass)
		{
			return ClassNotFoundError(ClassName, ClassError);
		}
	}

	TArray<AActor*> Actors;
	FString CollectionStop;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (FUnrealMCPUtils::ConsumeCancelRequest())
		{
			CollectionStop = TEXT("cancelled");
			break;
		}
		if (Actors.Num() >= MaxActors)
		{
			CollectionStop = TEXT("actors");
			break;
		}
		if (FPlatformTime::Seconds() > Deadline)
		{
			CollectionStop = TEXT("time");
			break;
		}
		AActor* Actor = *It;
		if (IsValid(Actor) && !Actor->IsA<AWorldSettings>())
		{
			Actors.Add(Actor);
		}
	}
	Actors.Sort([](const AActor& Left, const AActor& Right)
	{
		const FString LeftLevel = Left.GetLevel() && Left.GetLevel()->GetOutermost() ? Left.GetLevel()->GetOutermost()->GetName() : FString();
		const FString RightLevel = Right.GetLevel() && Right.GetLevel()->GetOutermost() ? Right.GetLevel()->GetOutermost()->GetName() : FString();
		if (LeftLevel != RightLevel)
		{
			return LeftLevel < RightLevel;
		}
		return Left.GetName() < Right.GetName();
	});

	auto MatchProperties = [&Filters, MatchMode, bCaseSensitive](
		const TSharedPtr<FJsonObject>& Properties,
		TSharedPtr<FJsonValue>& OutFirst,
		TSharedPtr<FJsonObject>& OutValues,
		FString& OutError) -> bool
	{
		OutFirst.Reset();
		OutValues = MakeShared<FJsonObject>();
		if (!Properties.IsValid())
		{
			return false;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Filter : Filters)
		{
			TSharedPtr<FJsonValue> Actual;
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Properties->Values)
			{
				if (Pair.Key.Equals(Filter.Key, ESearchCase::IgnoreCase))
				{
					Actual = Pair.Value;
					break;
				}
			}
			if (!Actual.IsValid())
			{
				return false;
			}
			if (!JsonValueMatches(Actual, Filter.Value, MatchMode, bCaseSensitive, OutError))
			{
				return false;
			}
			if (!OutFirst.IsValid())
			{
				OutFirst = Actual;
			}
			OutValues->SetField(Filter.Key, Actual);
		}
		return true;
	};

	static const TArray<FString> MatchFields = {
		TEXT("name"),
		TEXT("label"),
		TEXT("class"),
		TEXT("level"),
		TEXT("property"),
		TEXT("value"),
		TEXT("values"),
		TEXT("component"),
		TEXT("component_class"),
	};
	const bool bHasMatchFields = Params.IsValid() && Params->HasField(TEXT("fields"));
	FUnrealMCPJsonFieldSet MatchFieldSet;
	FString MatchFieldsError;
	if (bHasMatchFields)
	{
		if (!ParseJsonFieldSet(Params, TEXT("fields"), MatchFields, MatchFieldSet, MatchFieldsError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), MatchFieldsError);
		}
	}
	else
	{
		MatchFieldSet.bAll = false;
		for (const TCHAR* Field : {
			TEXT("name"), TEXT("label"), TEXT("class"), TEXT("level"), TEXT("property"),
			TEXT("value")})
		{
			MatchFieldSet.Fields.Add(Field);
		}
	}
	const bool bSearchComponents = GetBoolParam(Params, TEXT("search_components"), false);
	if (!bHasMatchFields && bSearchComponents)
	{
		MatchFieldSet.Fields.Add(TEXT("component"));
		MatchFieldSet.Fields.Add(TEXT("component_class"));
	}
	const bool bIncludeValues = MatchFieldSet.Matches(TEXT("values"));

	auto ReadFilterProperties = [&Filters](UObject* Target) -> TSharedPtr<FJsonObject>
	{
		TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Filter : Filters)
		{
			TSharedPtr<FJsonValue> Value;
			FString PropertyError;
			if (EditablePropertyToJson(Target, Filter.Key, Value, PropertyError)
				&& Value.IsValid())
			{
				Properties->SetField(Filter.Key, Value);
			}
		}
		return Properties->Values.Num() > 0 ? Properties : nullptr;
	};

	if (bSearchComponents)
	{
		const FString ComponentClassName = GetStringParam(Params, TEXT("component_class")).TrimStartAndEnd();
		const FString ComponentNameFilter = GetStringParam(Params, TEXT("component_name")).TrimStartAndEnd();
		int32 MaxComponents = 5000;
		if (!ReadIntRange(
			Params, TEXT("max_components"), 5000, 1, 100000, MaxComponents, RangeError))
		{
			return RangeError;
		}
		UClass* ComponentFilterClass = nullptr;
		if (!ComponentClassName.IsEmpty())
		{
			FString ComponentClassError;
			ComponentFilterClass = ResolveClass(ComponentClassName, ComponentClassError);
			if (!ComponentFilterClass)
			{
				return ClassNotFoundError(ComponentClassName, ComponentClassError);
			}
		}

		auto ComponentMatches = [&MatchProperties, &ReadFilterProperties](
			UObject* Target,
			TSharedPtr<FJsonValue>& OutValue,
			TSharedPtr<FJsonObject>& OutValues,
			bool& bOutFailed,
			FString& OutError)
		{
			bOutFailed = false;
			TSharedPtr<FJsonObject> Properties = ReadFilterProperties(Target);
			if (!Properties.IsValid())
			{
				return false;
			}
			return MatchProperties(Properties, OutValue, OutValues, OutError);
		};

		TArray<TSharedPtr<FJsonValue>> Matches;
		int32 Total = 0;
		int32 ScannedActors = 0;
		int32 ScannedComponents = 0;
		int32 LoadFailures = 0;
		FString Stopped;
		for (AActor* Actor : Actors)
		{
			if (FUnrealMCPUtils::ConsumeCancelRequest())
			{
				Stopped = TEXT("cancelled");
				break;
			}
			if (ScannedActors >= MaxActors)
			{
				Stopped = TEXT("actors");
				break;
			}
			if (FPlatformTime::Seconds() > Deadline)
			{
				Stopped = TEXT("time");
				break;
			}
			if (FilterClass && !Actor->IsA(FilterClass))
			{
				continue;
			}
			if (!NameFilter.IsEmpty()
				&& !Actor->GetName().Contains(NameFilter, SearchCase)
				&& !Actor->GetActorLabel().Contains(NameFilter, SearchCase))
			{
				continue;
			}
			++ScannedActors;
			TInlineComponentArray<UActorComponent*> Components;
			Actor->GetComponents(Components);
			for (UActorComponent* Component : Components)
			{
				if (ScannedComponents >= MaxComponents)
				{
					Stopped = TEXT("components");
					break;
				}
				if (FPlatformTime::Seconds() > Deadline)
				{
					Stopped = TEXT("time");
					break;
				}
				if (!IsValid(Component))
				{
					continue;
				}
				if (ComponentFilterClass && !Component->IsA(ComponentFilterClass))
				{
					continue;
				}
				if (!ComponentNameFilter.IsEmpty() && !Component->GetName().Contains(ComponentNameFilter, SearchCase))
				{
					continue;
				}
				++ScannedComponents;
				TSharedPtr<FJsonValue> Actual;
				TSharedPtr<FJsonObject> MatchedValues;
				FString MatchError;
				bool bSerializationFailed = false;
				if (!ComponentMatches(Component, Actual, MatchedValues, bSerializationFailed, MatchError))
				{
					if (!MatchError.IsEmpty())
					{
						return FUnrealMCPResult::Error(TEXT("InvalidRequest"), MatchError);
					}
					if (bSerializationFailed)
					{
						++LoadFailures;
					}
					continue;
				}
				const int32 MatchIndex = Total++;
				if (MatchIndex < Offset || MatchIndex >= Offset + Limit)
				{
					continue;
				}
				TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
				Row->SetStringField(TEXT("name"), Actor->GetName());
				Row->SetStringField(TEXT("label"), Actor->GetActorLabel());
				Row->SetStringField(TEXT("class"), Actor->GetClass()->GetPathName());
				Row->SetStringField(
					TEXT("level"),
					Actor->GetLevel() && Actor->GetLevel()->GetOutermost() ? Actor->GetLevel()->GetOutermost()->GetName() : FString());
				Row->SetStringField(TEXT("component"), Component->GetName());
				Row->SetStringField(TEXT("component_class"), Component->GetClass()->GetPathName());
				Row->SetStringField(TEXT("property"), Property);
				Row->SetField(TEXT("value"), Actual);
				if (bIncludeValues)
				{
					Row->SetObjectField(TEXT("values"), MatchedValues);
				}
				Matches.Add(MakeShareable(new FJsonValueObject(ProjectObject(Row, MatchFieldSet))));
			}
			if (!Stopped.IsEmpty())
			{
				break;
			}
		}

		if (Stopped.IsEmpty() && !CollectionStop.IsEmpty())
		{
			Stopped = CollectionStop;
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		if (PieInstance != INDEX_NONE)
		{
			Payload->SetNumberField(TEXT("pie_instance"), PieInstance);
		}
		Payload->SetBoolField(TEXT("search_components"), true);
		Payload->SetStringField(TEXT("property"), Property);
		Payload->SetField(TEXT("value"), Filters[0].Value);
		Payload->SetStringField(
			TEXT("match"),
			MatchMode == EUnrealMCPMatchMode::Contains ? TEXT("contains")
				: MatchMode == EUnrealMCPMatchMode::Regex ? TEXT("regex") : TEXT("eq"));
		TSharedPtr<FJsonObject> FiltersJson = MakeShared<FJsonObject>();
		for (const TPair<FString, TSharedPtr<FJsonValue>>& FilterJson : Filters)
		{
			FiltersJson->SetField(FilterJson.Key, FilterJson.Value);
		}
		Payload->SetObjectField(TEXT("properties"), FiltersJson);
		Payload->SetArrayField(TEXT("matches"), Matches);
		Payload->SetNumberField(TEXT("total"), Total);
		Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
		Payload->SetNumberField(TEXT("limit"), Limit);
		Payload->SetNumberField(TEXT("count"), Matches.Num());
		Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Matches.Num() < Total);
		Payload->SetNumberField(TEXT("scanned_actors"), ScannedActors);
		Payload->SetNumberField(TEXT("scanned_components"), ScannedComponents);
		Payload->SetNumberField(TEXT("max_actors"), MaxActors);
		Payload->SetNumberField(TEXT("max_components"), MaxComponents);
		Payload->SetBoolField(TEXT("scan_truncated"), !Stopped.IsEmpty());
		Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
		Payload->SetNumberField(TEXT("load_failures"), LoadFailures);
		Payload->SetStringField(TEXT("stopped_reason"), Stopped);
		Payload->SetNumberField(TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
		return FUnrealMCPResult::Ok(Payload);
	}

	TArray<TSharedPtr<FJsonValue>> Matches;
	int32 Total = 0;
	int32 Scanned = 0;
	int32 LoadFailures = 0;
	FString Stopped;
	const int32 ScanCount = FMath::Min(Actors.Num(), MaxActors);
	for (int32 Index = 0; Index < ScanCount; ++Index)
	{
		if (FUnrealMCPUtils::ConsumeCancelRequest())
		{
			Stopped = TEXT("cancelled");
			break;
		}
		if (FPlatformTime::Seconds() > Deadline)
		{
			Stopped = TEXT("time");
			break;
		}
		AActor* Actor = Actors[Index];
		if (FilterClass && !Actor->IsA(FilterClass))
		{
			continue;
		}
		if (!NameFilter.IsEmpty()
			&& !Actor->GetName().Contains(NameFilter, SearchCase)
			&& !Actor->GetActorLabel().Contains(NameFilter, SearchCase))
		{
			continue;
		}
		++Scanned;
		TSharedPtr<FJsonObject> Properties = ReadFilterProperties(Actor);
		if (!Properties.IsValid())
		{
			continue;
		}
		TSharedPtr<FJsonValue> Actual;
		TSharedPtr<FJsonObject> MatchedValues;
		FString MatchError;
		if (!MatchProperties(Properties, Actual, MatchedValues, MatchError))
		{
			if (!MatchError.IsEmpty())
			{
				return FUnrealMCPResult::Error(TEXT("InvalidRequest"), MatchError);
			}
			continue;
		}
		const int32 MatchIndex = Total++;
		if (MatchIndex < Offset || MatchIndex >= Offset + Limit)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("name"), Actor->GetName());
		Row->SetStringField(TEXT("label"), Actor->GetActorLabel());
		Row->SetStringField(TEXT("class"), Actor->GetClass()->GetPathName());
		Row->SetStringField(
			TEXT("level"),
			Actor->GetLevel() && Actor->GetLevel()->GetOutermost() ? Actor->GetLevel()->GetOutermost()->GetName() : FString());
		Row->SetStringField(TEXT("property"), Property);
		Row->SetField(TEXT("value"), Actual);
		if (bIncludeValues)
		{
			Row->SetObjectField(TEXT("values"), MatchedValues);
		}
		Matches.Add(MakeShareable(new FJsonValueObject(ProjectObject(Row, MatchFieldSet))));
	}

	if (Stopped.IsEmpty() && !CollectionStop.IsEmpty())
	{
		Stopped = CollectionStop;
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	if (PieInstance != INDEX_NONE)
	{
		Payload->SetNumberField(TEXT("pie_instance"), PieInstance);
	}
	Payload->SetStringField(TEXT("property"), Property);
	Payload->SetField(TEXT("value"), Filters[0].Value);
	Payload->SetStringField(
		TEXT("match"),
		MatchMode == EUnrealMCPMatchMode::Contains ? TEXT("contains")
			: MatchMode == EUnrealMCPMatchMode::Regex ? TEXT("regex") : TEXT("eq"));
	TSharedPtr<FJsonObject> FiltersJson = MakeShared<FJsonObject>();
	for (const TPair<FString, TSharedPtr<FJsonValue>>& FilterJson : Filters)
	{
		FiltersJson->SetField(FilterJson.Key, FilterJson.Value);
	}
	Payload->SetObjectField(TEXT("properties"), FiltersJson);
	Payload->SetArrayField(TEXT("matches"), Matches);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Matches.Num());
	Payload->SetBoolField(TEXT("truncated"), Offset + Matches.Num() < Total);
	Payload->SetNumberField(TEXT("scanned_actors"), Scanned);
	Payload->SetNumberField(TEXT("max_actors"), MaxActors);
	Payload->SetBoolField(TEXT("scan_truncated"), !Stopped.IsEmpty() || Actors.Num() > MaxActors);
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty() && Actors.Num() <= MaxActors);
	Payload->SetNumberField(TEXT("load_failures"), LoadFailures);
	Payload->SetStringField(
		TEXT("stopped_reason"), !Stopped.IsEmpty() ? Stopped : (Actors.Num() > MaxActors ? TEXT("actors") : TEXT("")));
	Payload->SetNumberField(TEXT("elapsed_ms"), static_cast<int32>((FPlatformTime::Seconds() - Started) * 1000.0));
	return FUnrealMCPResult::Ok(Payload);
}
