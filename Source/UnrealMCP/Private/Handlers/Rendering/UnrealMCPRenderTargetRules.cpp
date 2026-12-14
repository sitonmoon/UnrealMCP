// Shared rules for the RenderTarget handlers.

#include "Handlers/Rendering/UnrealMCPRenderTargetRules.h"

#include "CoreMinimal.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/TextureRenderTargetCube.h"
#include "Utils/UnrealMCPUtils.h"

namespace _RenderTargetHandler
{
extern const FormatEntry GRenderTargetFormats[] = {
		{TEXT("r8"), RTF_R8},
		{TEXT("rg8"), RTF_RG8},
		{TEXT("rgba8"), RTF_RGBA8},
		{TEXT("rgba8_srgb"), RTF_RGBA8_SRGB},
		{TEXT("r16f"), RTF_R16f},
		{TEXT("rg16f"), RTF_RG16f},
		{TEXT("rgba16f"), RTF_RGBA16f},
		{TEXT("r32f"), RTF_R32f},
		{TEXT("rg32f"), RTF_RG32f},
		{TEXT("rgba32f"), RTF_RGBA32f},
		{TEXT("rgb10a2"), RTF_RGB10A2},
	};

	FString FormatToString(ETextureRenderTargetFormat Format){
		for (const FormatEntry& Entry : GRenderTargetFormats)
		{
			if (Entry.Value == Format)
			{
				return Entry.Name;
			}
		}
		return FString();
	}

	bool FindFormat(const FString& Text, ETextureRenderTargetFormat& OutFormat){
		FString Name = Text;
		if (Name.StartsWith(TEXT("RTF_"), ESearchCase::IgnoreCase))
		{
			Name.RightChopInline(4);
		}
		Name.ToLowerInline();
		for (const FormatEntry& Entry : GRenderTargetFormats)
		{
			if (Name.Equals(Entry.Name))
			{
				OutFormat = Entry.Value;
				return true;
			}
		}
		return false;
	}

	bool ReadFormat(const TSharedPtr<FJsonObject>& Params, bool bRequired, bool& bPresent, ETextureRenderTargetFormat& OutFormat, FString& OutError){
		bPresent = false;
		if (!Params.IsValid() || !Params->HasField(TEXT("format")))
		{
			if (bRequired)
			{
				OutError = TEXT("format is required");
				return false;
			}
			return true;
		}
		FString Text;
		if (!Params->TryGetStringField(TEXT("format"), Text) || Text.IsEmpty())
		{
			OutError = TEXT("format must be a string");
			return false;
		}
		if (!FindFormat(Text, OutFormat))
		{
			OutError = FString::Printf(TEXT("Unknown format '%s'"), *Text);
			return false;
		}
		bPresent = true;
		return true;
	}

	bool ReadPositiveSize(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool bRequired, bool& bPresent, int32& OutValue, FString& OutError){
		if (!FUnrealMCPUtils::TryReadPresentInt(Params, Key, bPresent, OutValue, OutError))
		{
			return false;
		}
		if (!bPresent)
		{
			if (bRequired)
			{
				OutError = FString::Printf(TEXT("%s is required"), Key);
				return false;
			}
			return true;
		}
		if (OutValue <= 0)
		{
			OutError = FString::Printf(TEXT("%s must be an integer > 0"), Key);
			return false;
		}
		return true;
	}

	bool ReadLinearChannel(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Channel,
		bool& bSet,
		float& OutValue,
		FString& OutError){
		bSet = false;
		if (!Object.IsValid() || !Object->HasField(Channel))
		{
			return true;
		}
		double Number = 0.0;
		if (!Object->TryGetNumberField(Channel, Number) || !FMath::IsFinite(Number))
		{
			OutError = FString::Printf(TEXT("clear_color.%s must be a number"), Channel);
			return false;
		}
		OutValue = static_cast<float>(Number);
		bSet = true;
		return true;
	}

	bool ReadClearColor(const TSharedPtr<FJsonObject>& Params, const FLinearColor& Current, bool& bPresent, FLinearColor& OutColor, FString& OutError){
		bPresent = false;
		OutColor = Current;
		if (!Params.IsValid() || !Params->HasField(TEXT("clear_color")))
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* ObjectPtr = nullptr;
		if (!Params->TryGetObjectField(TEXT("clear_color"), ObjectPtr) || !ObjectPtr || !ObjectPtr->IsValid())
		{
			OutError = TEXT("clear_color must be an object");
			return false;
		}
		bool bRed = false;
		bool bGreen = false;
		bool bBlue = false;
		bool bAlpha = false;
		float Red = Current.R;
		float Green = Current.G;
		float Blue = Current.B;
		float Alpha = Current.A;
		if (!ReadLinearChannel(*ObjectPtr, TEXT("r"), bRed, Red, OutError)
			|| !ReadLinearChannel(*ObjectPtr, TEXT("g"), bGreen, Green, OutError)
			|| !ReadLinearChannel(*ObjectPtr, TEXT("b"), bBlue, Blue, OutError)
			|| !ReadLinearChannel(*ObjectPtr, TEXT("a"), bAlpha, Alpha, OutError))
		{
			return false;
		}
		if (!bRed && !bGreen && !bBlue && !bAlpha)
		{
			OutError = TEXT("clear_color requires at least one of r, g, b, a");
			return false;
		}
		OutColor = FLinearColor(Red, Green, Blue, Alpha);
		bPresent = true;
		return true;
	}

	bool ColorsEqual(const FLinearColor& A, const FLinearColor& B){
		return FMath::IsNearlyEqual(A.R, B.R)
			&& FMath::IsNearlyEqual(A.G, B.G)
			&& FMath::IsNearlyEqual(A.B, B.B)
			&& FMath::IsNearlyEqual(A.A, B.A);
	}

	void Apply2DFormat(UTextureRenderTarget2D* Texture, ETextureRenderTargetFormat Format){
		Texture->RenderTargetFormat = Format;
		Texture->OverrideFormat = PF_Unknown;
		Texture->bForceLinearGamma = Format == RTF_RGBA8_SRGB ? 0 : 1;
		Texture->SRGB = Texture->IsSRGB() ? 1 : 0;
	}

	bool SizeWithinLimit(int32 SizeX, int32 SizeY, FString& OutError){
		if (SizeX > GTextureRenderTarget2DMaxSizeX || SizeY > GTextureRenderTarget2DMaxSizeY)
		{
			OutError = FString::Printf(
				TEXT("size must be within %d by %d"),
				GTextureRenderTarget2DMaxSizeX,
				GTextureRenderTarget2DMaxSizeY);
			return false;
		}
		return true;
	}

	TSharedPtr<FJsonObject> ToJson2D(const UTextureRenderTarget2D* Texture){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Texture->GetPathName());
		Payload->SetStringField(TEXT("name"), Texture->GetName());
		Payload->SetNumberField(TEXT("size_x"), Texture->SizeX);
		Payload->SetNumberField(TEXT("size_y"), Texture->SizeY);
		Payload->SetStringField(TEXT("format"), FormatToString(Texture->RenderTargetFormat));
		Payload->SetObjectField(TEXT("clear_color"), FUnrealMCPUtils::ColorToJson(Texture->ClearColor));
		Payload->SetStringField(TEXT("address_x"), FUnrealMCPUtils::TextureAddressToString(Texture->AddressX.GetValue()));
		Payload->SetStringField(TEXT("address_y"), FUnrealMCPUtils::TextureAddressToString(Texture->AddressY.GetValue()));
		Payload->SetBoolField(TEXT("auto_generate_mips"), Texture->bAutoGenerateMips != 0);
		Payload->SetStringField(TEXT("mips_sampler_filter"), FUnrealMCPUtils::TextureFilterToString(static_cast<int32>(Texture->MipsSamplerFilter.GetValue())));
		Payload->SetStringField(TEXT("mips_address_u"), FUnrealMCPUtils::TextureAddressToString(Texture->MipsAddressU.GetValue()));
		Payload->SetStringField(TEXT("mips_address_v"), FUnrealMCPUtils::TextureAddressToString(Texture->MipsAddressV.GetValue()));
		Payload->SetNumberField(TEXT("target_gamma"), Texture->TargetGamma);
		Payload->SetBoolField(TEXT("gpu_shared"), Texture->bGPUSharedFlag != 0);
		return Payload;
	}

	TSharedPtr<FJsonObject> CubeToJson(const UTextureRenderTargetCube* Texture){
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Texture->GetPathName());
		Payload->SetStringField(TEXT("name"), Texture->GetName());
		Payload->SetNumberField(TEXT("size"), Texture->SizeX);
		Payload->SetBoolField(TEXT("hdr"), Texture->bHDR != 0);
		Payload->SetStringField(TEXT("format"), FUnrealMCPUtils::PixelFormatToString(static_cast<int32>(Texture->GetFormat())));
		Payload->SetObjectField(TEXT("clear_color"), FUnrealMCPUtils::ColorToJson(Texture->ClearColor));
		Payload->SetNumberField(TEXT("target_gamma"), Texture->TargetGamma);
		return Payload;
	}
}
