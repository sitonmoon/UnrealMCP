#include "Handlers/Rendering/UnrealMCPVolumeTextureHandler.h"

#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "Utils/UnrealMCPUtils.h"

namespace _VolumeTextureHandler
{
	TSharedPtr<FJsonObject> ToJson(const UVolumeTexture* Texture)
	{
		const FUnrealMCPTextureSource Source = FUnrealMCPUtils::ReadTextureSource(Texture);
		const int32 SizeX = Source.bValid ? Source.SizeX : Texture->GetSizeX();
		const int32 SizeY = Source.bValid ? Source.SizeY : Texture->GetSizeY();
		const int32 SizeZ = Source.bValid ? Source.SliceCount : Texture->GetSizeZ();
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Texture->GetPathName());
		Payload->SetStringField(TEXT("name"), Texture->GetName());
		Payload->SetNumberField(TEXT("size_x"), SizeX);
		Payload->SetNumberField(TEXT("size_y"), SizeY);
		Payload->SetNumberField(TEXT("size_z"), SizeZ);
		Payload->SetStringField(TEXT("source_format"), Source.SourceFormat);
		Payload->SetNumberField(TEXT("source_mip_count"), Source.SourceMipCount);
		Payload->SetStringField(TEXT("source_texture"), FUnrealMCPUtils::AssetPathOrEmpty(Texture->Source2DTexture));
		Payload->SetNumberField(TEXT("tile_size_x"), Texture->Source2DTileSizeX);
		Payload->SetNumberField(TEXT("tile_size_y"), Texture->Source2DTileSizeY);
		FUnrealMCPUtils::AppendTextureSettingsJson(FUnrealMCPUtils::ReadTextureSettings(Texture), Payload);
		Payload->SetArrayField(TEXT("source_files"), FUnrealMCPUtils::StringArrayToJson(FUnrealMCPUtils::TextureSourceFiles(Texture)));
		Payload->SetStringField(TEXT("pixel_format"), FUnrealMCPUtils::PixelFormatToString(static_cast<int32>(Texture->GetPixelFormat())));
		return Payload;
	}

	bool LoadSource(const FString& Path, UTexture2D*& OutTexture, FString& OutCode, FString& OutError)
	{
		OutTexture = nullptr;
		if (Path.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("source must be a Texture2D path");
			return false;
		}
		FString LoadError;
		UObject* Object = FUnrealMCPUtils::LoadAsset(Path, LoadError);
		if (!Object)
		{
			OutCode = TEXT("AssetNotFound");
			OutError = LoadError;
			return false;
		}
		if (Object->GetClass() != UTexture2D::StaticClass())
		{
			OutCode = TEXT("NotTexture2D");
			OutError = FString::Printf(TEXT("Asset '%s' is not a Texture2D"), *Path);
			return false;
		}
		OutTexture = static_cast<UTexture2D*>(Object);
		return true;
	}

	bool DefaultTiles(const UTexture2D* Source, int32& OutX, int32& OutY)
	{
		const int32 SizeX = Source->Source.GetSizeX();
		const int32 SizeY = Source->Source.GetSizeY();
		if (SizeX <= 0 || SizeY <= 0)
		{
			return false;
		}
		const int32 NumPixels = SizeX * SizeY;
		const int32 TileSize = FMath::RoundToInt(FMath::Pow(static_cast<float>(NumPixels), 1.0f / 3.0f));
		if (TileSize <= 0)
		{
			return false;
		}
		const int32 NumTilesBySide = FMath::RoundToInt(FMath::Sqrt(static_cast<float>(SizeX / TileSize) * static_cast<float>(SizeY / TileSize)));
		if (NumTilesBySide <= 0)
		{
			return false;
		}
		OutX = SizeX / NumTilesBySide;
		OutY = SizeY / NumTilesBySide;
		return OutX > 0 && OutY > 0;
	}

	bool ReadOptionalPositive(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, int32& OutValue, FString& OutError)
	{
		if (!FUnrealMCPUtils::TryReadPresentInt(Params, Key, bPresent, OutValue, OutError))
		{
			return false;
		}
		if (bPresent && OutValue <= 0)
		{
			OutError = FString::Printf(TEXT("%s must be an integer > 0"), Key);
			return false;
		}
		return true;
	}

	bool ApplySource(UVolumeTexture* Texture, UTexture2D* Source, int32 TileX, int32 TileY)
	{
		Texture->SRGB = Source->SRGB;
		Texture->Source2DTexture = Source;
		Texture->Source2DTileSizeX = TileX;
		Texture->Source2DTileSizeY = TileY;
		if (!Texture->UpdateSourceFromSourceTexture())
		{
			return false;
		}
		Texture->UpdateResource();
		return true;
	}
}

FUnrealMCPResult FUnrealMCPVolumeTextureHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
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
	if (Method == TEXT("set_source"))
	{
		return HandleSetSource(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPVolumeTextureHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	bool bHasSource = false;
	FString SourcePath;
	if (Params.IsValid() && Params->HasField(TEXT("source")))
	{
		if (!Params->TryGetStringField(TEXT("source"), SourcePath))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("source must be a Texture2D path"));
		}
		bHasSource = !SourcePath.IsEmpty();
	}
	bool bTileX = false;
	bool bTileY = false;
	int32 TileX = 0;
	int32 TileY = 0;
	if (!_VolumeTextureHandler::ReadOptionalPositive(Params, TEXT("tile_size_x"), bTileX, TileX, Error)
		|| !_VolumeTextureHandler::ReadOptionalPositive(Params, TEXT("tile_size_y"), bTileY, TileY, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if ((bTileX || bTileY) && !bHasSource)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tile size requires source"));
	}
	if (bHasSource && bTileX != bTileY)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tile_size_x and tile_size_y must be set together"));
	}

	UTexture2D* Source = nullptr;
	if (bHasSource && !_VolumeTextureHandler::LoadSource(SourcePath, Source, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (bHasSource && !bTileX && !_VolumeTextureHandler::DefaultTiles(Source, TileX, TileY))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Could not derive tile size from source"));
	}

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

	UVolumeTexture* Texture = NewObject<UVolumeTexture>(Package, *Parsed.AssetName, RF_Public | RF_Standalone);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(TEXT("ImportFailed"), TEXT("Failed to create volume texture"));
	}
	Texture->MipGenSettings = TMGS_FromTextureGroup;
	Texture->NeverStream = true;
	Texture->CompressionNone = false;
	if (bHasSource)
	{
		if (!_VolumeTextureHandler::ApplySource(Texture, Source, TileX, TileY))
		{
			FUnrealMCPUtils::DiscardNewAsset(Texture);
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Volume source could not be built"));
		}
	}
	else
	{
		const uint8 Texel[] = {0, 0, 0, 255};
		Texture->Source.Init(1, 1, 1, 1, TSF_BGRA8, Texel);
		Texture->UpdateResource();
	}

	FUnrealMCPUtils::RegisterCreatedAsset(Texture);
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _VolumeTextureHandler::ToJson(Texture), true);
}

FUnrealMCPResult FUnrealMCPVolumeTextureHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UVolumeTexture* Texture = FUnrealMCPUtils::LoadExactClassAsset<UVolumeTexture>(Params, TEXT("NotVolumeTexture"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_VolumeTextureHandler::ToJson(Texture));
}

FUnrealMCPResult FUnrealMCPVolumeTextureHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UVolumeTexture* Texture = FUnrealMCPUtils::LoadExactClassAsset<UVolumeTexture>(Params, TEXT("NotVolumeTexture"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	FUnrealMCPTextureSettings Desired;
	bool bAny = false;
	if (!FUnrealMCPUtils::BuildTextureSettings(Texture, Params, Desired, bAny, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!bAny)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one texture setting is required"));
	}
	if (FUnrealMCPUtils::TextureSettingsEqual(Desired, FUnrealMCPUtils::ReadTextureSettings(Texture)))
	{
		return FUnrealMCPResult::Ok(_VolumeTextureHandler::ToJson(Texture));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Texture, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPUtils::ApplyTextureSettings(Texture, Desired);
	Texture->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _VolumeTextureHandler::ToJson(Texture));
}

FUnrealMCPResult FUnrealMCPVolumeTextureHandler::HandleSetSource(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UVolumeTexture* Texture = FUnrealMCPUtils::LoadExactClassAsset<UVolumeTexture>(Params, TEXT("NotVolumeTexture"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FString SourcePath = FUnrealMCPUtils::GetStringParam(Params, TEXT("source"));
	UTexture2D* Source = nullptr;
	if (!_VolumeTextureHandler::LoadSource(SourcePath, Source, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	bool bTileX = false;
	bool bTileY = false;
	int32 TileX = 0;
	int32 TileY = 0;
	if (!_VolumeTextureHandler::ReadOptionalPositive(Params, TEXT("tile_size_x"), bTileX, TileX, Error)
		|| !_VolumeTextureHandler::ReadOptionalPositive(Params, TEXT("tile_size_y"), bTileY, TileY, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bTileX || !bTileY)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("tile_size_x and tile_size_y are required"));
	}
	if (Texture->Source2DTexture == Source && Texture->Source2DTileSizeX == TileX && Texture->Source2DTileSizeY == TileY)
	{
		return FUnrealMCPResult::Ok(_VolumeTextureHandler::ToJson(Texture));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Texture, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	UTexture2D* PreviousSource = Texture->Source2DTexture;
	const int32 PreviousX = Texture->Source2DTileSizeX;
	const int32 PreviousY = Texture->Source2DTileSizeY;
	const uint8 PreviousSRGB = Texture->SRGB;
	if (!_VolumeTextureHandler::ApplySource(Texture, Source, TileX, TileY))
	{
		Texture->Source2DTexture = PreviousSource;
		Texture->Source2DTileSizeX = PreviousX;
		Texture->Source2DTileSizeY = PreviousY;
		Texture->SRGB = PreviousSRGB;
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Volume source could not be built"));
	}
	Texture->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _VolumeTextureHandler::ToJson(Texture));
}
