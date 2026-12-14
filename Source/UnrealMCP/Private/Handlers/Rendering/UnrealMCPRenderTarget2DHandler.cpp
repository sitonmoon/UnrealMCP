// 2D render target handler.

#include "Handlers/Rendering/UnrealMCPRenderTarget2DHandler.h"

#include "CoreMinimal.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/TextureRenderTargetCube.h"
#include "Handlers/Rendering/UnrealMCPRenderTargetRules.h"
#include "Utils/UnrealMCPUtils.h"

FUnrealMCPResult FUnrealMCPRenderTarget2DHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create"))
	{
		return HandleCreate(Params);
	}
	if (Method == TEXT("get_info"))
	{
		return HandleGetInfo(Params);
	}
	if (Method == TEXT("set_settings"))
	{
		return HandleSetSettings(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPRenderTarget2DHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	bool bSizeX = false;
	bool bSizeY = false;
	int32 SizeX = 0;
	int32 SizeY = 0;
	if (!_RenderTargetHandler::ReadPositiveSize(Params, TEXT("size_x"), true, bSizeX, SizeX, Error)
		|| !_RenderTargetHandler::ReadPositiveSize(Params, TEXT("size_y"), true, bSizeY, SizeY, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!_RenderTargetHandler::SizeWithinLimit(SizeX, SizeY, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bFormat = false;
	ETextureRenderTargetFormat Format = RTF_RGBA8;
	if (!_RenderTargetHandler::ReadFormat(Params, true, bFormat, Format, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	FString Code;
	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		if (Code == TEXT("AlreadyExists"))
		{
			Code = TEXT("AssetExists");
		}
		return FUnrealMCPResult::Error(Code, Error);
	}

	UTextureRenderTarget2D* Texture = NewObject<UTextureRenderTarget2D>(Package, *Parsed.AssetName, RF_Public | RF_Standalone);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(TEXT("ImportFailed"), TEXT("Failed to create render target"));
	}
	bool bClear = false;
	FLinearColor Clear = Texture->ClearColor;
	bool bAddressX = false;
	bool bAddressY = false;
	int32 AddressX = Texture->AddressX.GetValue();
	int32 AddressY = Texture->AddressY.GetValue();
	bool bMips = false;
	bool bAutoMips = false;
	bool bFilter = false;
	int32 Filter = Texture->MipsSamplerFilter.GetValue();
	bool bAddressU = false;
	bool bAddressV = false;
	int32 AddressU = Texture->MipsAddressU.GetValue();
	int32 AddressV = Texture->MipsAddressV.GetValue();
	bool bGamma = false;
	double Gamma = Texture->TargetGamma;
	bool bShared = false;
	bool bGpuShared = false;
	if (!_RenderTargetHandler::ReadClearColor(Params, Clear, bClear, Clear, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_x"), bAddressX, AddressX, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_y"), bAddressY, AddressY, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("auto_generate_mips"), bMips, bAutoMips, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("mips_address_u"), bAddressU, AddressU, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("mips_address_v"), bAddressV, AddressV, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("target_gamma"), bGamma, Gamma, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("gpu_shared"), bShared, bGpuShared, Error))
	{
		FUnrealMCPUtils::DiscardNewAsset(Texture);
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Params.IsValid() && Params->HasField(TEXT("mips_sampler_filter")))
	{
		FString FilterText;
		if (!Params->TryGetStringField(TEXT("mips_sampler_filter"), FilterText))
		{
			FUnrealMCPUtils::DiscardNewAsset(Texture);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mips_sampler_filter must be a string"));
		}
		if (!FUnrealMCPUtils::ReadTextureFilter(Params, TEXT("mips_sampler_filter"), bFilter, Filter, Error))
		{
			FUnrealMCPUtils::DiscardNewAsset(Texture);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}

	_RenderTargetHandler::Apply2DFormat(Texture, Format);
	Texture->ClearColor = Clear;
	Texture->AddressX = static_cast<TextureAddress>(AddressX);
	Texture->AddressY = static_cast<TextureAddress>(AddressY);
	if (bMips)
	{
		Texture->bAutoGenerateMips = bAutoMips ? 1 : 0;
	}
	if (bFilter)
	{
		Texture->MipsSamplerFilter = static_cast<TextureFilter>(Filter);
	}
	Texture->MipsAddressU = static_cast<TextureAddress>(AddressU);
	Texture->MipsAddressV = static_cast<TextureAddress>(AddressV);
	if (bGamma)
	{
		Texture->TargetGamma = static_cast<float>(Gamma);
	}
	if (bShared)
	{
		Texture->bGPUSharedFlag = bGpuShared ? 1 : 0;
	}
	Texture->InitAutoFormat(static_cast<uint32>(SizeX), static_cast<uint32>(SizeY));
	FUnrealMCPUtils::RegisterCreatedAsset(Texture);
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _RenderTargetHandler::ToJson2D(Texture), true);
}

FUnrealMCPResult FUnrealMCPRenderTarget2DHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureRenderTarget2D* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureRenderTarget2D>(Params, TEXT("NotRenderTarget2D"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_RenderTargetHandler::ToJson2D(Texture));
}

FUnrealMCPResult FUnrealMCPRenderTarget2DHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureRenderTarget2D* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureRenderTarget2D>(Params, TEXT("NotRenderTarget2D"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bSizeX = false;
	bool bSizeY = false;
	int32 SizeX = Texture->SizeX;
	int32 SizeY = Texture->SizeY;
	bool bFormat = false;
	ETextureRenderTargetFormat Format = Texture->RenderTargetFormat;
	bool bClear = false;
	FLinearColor Clear = Texture->ClearColor;
	bool bAddressX = false;
	bool bAddressY = false;
	int32 AddressX = Texture->AddressX.GetValue();
	int32 AddressY = Texture->AddressY.GetValue();
	bool bMips = false;
	bool bAutoMips = Texture->bAutoGenerateMips != 0;
	bool bAddressU = false;
	bool bAddressV = false;
	int32 AddressU = Texture->MipsAddressU.GetValue();
	int32 AddressV = Texture->MipsAddressV.GetValue();
	bool bGamma = false;
	double Gamma = Texture->TargetGamma;
	bool bShared = false;
	bool bGpuShared = Texture->bGPUSharedFlag != 0;
	bool bFilter = false;
	int32 Filter = Texture->MipsSamplerFilter.GetValue();
	if (!_RenderTargetHandler::ReadPositiveSize(Params, TEXT("size_x"), false, bSizeX, SizeX, Error)
		|| !_RenderTargetHandler::ReadPositiveSize(Params, TEXT("size_y"), false, bSizeY, SizeY, Error)
		|| !_RenderTargetHandler::ReadFormat(Params, false, bFormat, Format, Error)
		|| !_RenderTargetHandler::ReadClearColor(Params, Clear, bClear, Clear, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_x"), bAddressX, AddressX, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_y"), bAddressY, AddressY, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("auto_generate_mips"), bMips, bAutoMips, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("mips_address_u"), bAddressU, AddressU, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("mips_address_v"), bAddressV, AddressV, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("target_gamma"), bGamma, Gamma, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("gpu_shared"), bShared, bGpuShared, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Params.IsValid() && Params->HasField(TEXT("mips_sampler_filter")))
	{
		if (!FUnrealMCPUtils::ReadTextureFilter(Params, TEXT("mips_sampler_filter"), bFilter, Filter, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
	}
	if ((bSizeX || bSizeY) && !_RenderTargetHandler::SizeWithinLimit(SizeX, SizeY, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	const bool bAny = bSizeX || bSizeY || bFormat || bClear || bAddressX || bAddressY || bMips || bFilter || bAddressU || bAddressV || bGamma || bShared;
	if (!bAny)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one render target setting is required"));
	}
	const bool bUnchanged = SizeX == Texture->SizeX
		&& SizeY == Texture->SizeY
		&& (!bFormat || Format == Texture->RenderTargetFormat)
		&& _RenderTargetHandler::ColorsEqual(Clear, Texture->ClearColor)
		&& AddressX == Texture->AddressX.GetValue()
		&& AddressY == Texture->AddressY.GetValue()
		&& bAutoMips == (Texture->bAutoGenerateMips != 0)
		&& Filter == Texture->MipsSamplerFilter.GetValue()
		&& AddressU == Texture->MipsAddressU.GetValue()
		&& AddressV == Texture->MipsAddressV.GetValue()
		&& FMath::IsNearlyEqual(static_cast<float>(Gamma), Texture->TargetGamma)
		&& bGpuShared == (Texture->bGPUSharedFlag != 0);
	if (bUnchanged)
	{
		return FUnrealMCPResult::Ok(_RenderTargetHandler::ToJson2D(Texture));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Texture, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (bFormat)
	{
		_RenderTargetHandler::Apply2DFormat(Texture, Format);
	}
	Texture->ClearColor = Clear;
	Texture->AddressX = static_cast<TextureAddress>(AddressX);
	Texture->AddressY = static_cast<TextureAddress>(AddressY);
	Texture->bAutoGenerateMips = bAutoMips ? 1 : 0;
	Texture->MipsSamplerFilter = static_cast<TextureFilter>(Filter);
	Texture->MipsAddressU = static_cast<TextureAddress>(AddressU);
	Texture->MipsAddressV = static_cast<TextureAddress>(AddressV);
	Texture->TargetGamma = static_cast<float>(Gamma);
	Texture->bGPUSharedFlag = bGpuShared ? 1 : 0;
	Texture->InitAutoFormat(static_cast<uint32>(SizeX), static_cast<uint32>(SizeY));
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _RenderTargetHandler::ToJson2D(Texture));
}
