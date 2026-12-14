// Cube render target handler.

#include "Handlers/Rendering/UnrealMCPRenderTargetCubeHandler.h"

#include "CoreMinimal.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/TextureRenderTargetCube.h"
#include "Handlers/Rendering/UnrealMCPRenderTargetRules.h"
#include "Utils/UnrealMCPUtils.h"

FUnrealMCPResult FUnrealMCPRenderTargetCubeHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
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

FUnrealMCPResult FUnrealMCPRenderTargetCubeHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	bool bSize = false;
	int32 Size = 0;
	if (!_RenderTargetHandler::ReadPositiveSize(Params, TEXT("size"), true, bSize, Size, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bHdrPresent = false;
	bool bHdr = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("hdr"), bHdrPresent, bHdr, Error))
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

	UTextureRenderTargetCube* Texture = NewObject<UTextureRenderTargetCube>(Package, *Parsed.AssetName, RF_Public | RF_Standalone);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(TEXT("ImportFailed"), TEXT("Failed to create render target"));
	}
	bool bClear = false;
	FLinearColor Clear = Texture->ClearColor;
	bool bGamma = false;
	double Gamma = Texture->TargetGamma;
	if (!_RenderTargetHandler::ReadClearColor(Params, Clear, bClear, Clear, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("target_gamma"), bGamma, Gamma, Error))
	{
		FUnrealMCPUtils::DiscardNewAsset(Texture);
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	Texture->bHDR = bHdr ? 1 : 0;
	Texture->OverrideFormat = PF_Unknown;
	Texture->ClearColor = Clear;
	if (bGamma)
	{
		Texture->TargetGamma = static_cast<float>(Gamma);
	}
	Texture->InitAutoFormat(static_cast<uint32>(Size));
	FUnrealMCPUtils::RegisterCreatedAsset(Texture);
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _RenderTargetHandler::CubeToJson(Texture), true);
}

FUnrealMCPResult FUnrealMCPRenderTargetCubeHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureRenderTargetCube* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureRenderTargetCube>(Params, TEXT("NotRenderTargetCube"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_RenderTargetHandler::CubeToJson(Texture));
}

FUnrealMCPResult FUnrealMCPRenderTargetCubeHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureRenderTargetCube* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureRenderTargetCube>(Params, TEXT("NotRenderTargetCube"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	bool bSize = false;
	int32 Size = Texture->SizeX;
	bool bHdrPresent = false;
	bool bHdr = Texture->bHDR != 0;
	bool bClear = false;
	FLinearColor Clear = Texture->ClearColor;
	bool bGamma = false;
	double Gamma = Texture->TargetGamma;
	if (!_RenderTargetHandler::ReadPositiveSize(Params, TEXT("size"), false, bSize, Size, Error)
		|| !FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("hdr"), bHdrPresent, bHdr, Error)
		|| !_RenderTargetHandler::ReadClearColor(Params, Clear, bClear, Clear, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("target_gamma"), bGamma, Gamma, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bSize && !bHdrPresent && !bClear && !bGamma)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one render target setting is required"));
	}
	if (Size == Texture->SizeX
		&& bHdr == (Texture->bHDR != 0)
		&& _RenderTargetHandler::ColorsEqual(Clear, Texture->ClearColor)
		&& FMath::IsNearlyEqual(static_cast<float>(Gamma), Texture->TargetGamma))
	{
		return FUnrealMCPResult::Ok(_RenderTargetHandler::CubeToJson(Texture));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Texture, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	Texture->bHDR = bHdr ? 1 : 0;
	Texture->ClearColor = Clear;
	Texture->TargetGamma = static_cast<float>(Gamma);
	Texture->InitAutoFormat(static_cast<uint32>(Size));
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _RenderTargetHandler::CubeToJson(Texture));
}
