// Shared rules for the RenderTarget handlers.
#pragma once

#include "CoreMinimal.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/TextureRenderTargetCube.h"
#include "Utils/UnrealMCPUtils.h"


namespace _RenderTargetHandler
{
	struct FormatEntry
	{
		const TCHAR* Name;
		ETextureRenderTargetFormat Value;
	};

extern const FormatEntry GRenderTargetFormats[];

	FString FormatToString(ETextureRenderTargetFormat Format);

	bool FindFormat(const FString& Text, ETextureRenderTargetFormat& OutFormat);

	bool ReadFormat(const TSharedPtr<FJsonObject>& Params, bool bRequired, bool& bPresent, ETextureRenderTargetFormat& OutFormat, FString& OutError);

	bool ReadPositiveSize(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool bRequired, bool& bPresent, int32& OutValue, FString& OutError);

	bool ReadLinearChannel(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Channel,
		bool& bSet,
		float& OutValue,
		FString& OutError);

	bool ReadClearColor(const TSharedPtr<FJsonObject>& Params, const FLinearColor& Current, bool& bPresent, FLinearColor& OutColor, FString& OutError);

	bool ColorsEqual(const FLinearColor& A, const FLinearColor& B);

	void Apply2DFormat(UTextureRenderTarget2D* Texture, ETextureRenderTargetFormat Format);

	bool SizeWithinLimit(int32 SizeX, int32 SizeY, FString& OutError);

	TSharedPtr<FJsonObject> ToJson2D(const UTextureRenderTarget2D* Texture);

	TSharedPtr<FJsonObject> CubeToJson(const UTextureRenderTargetCube* Texture);
}
