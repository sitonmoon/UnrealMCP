#include "Handlers/Rendering/UnrealMCPTextureLightProfileHandler.h"

#include "Engine/Texture2D.h"
#include "Engine/TextureLightProfile.h"
#include "Misc/Paths.h"
#include "Utils/UnrealMCPUtils.h"

namespace _TextureLightProfileHandler
{
	const TCHAR* GIesExtensions[] = {
		TEXT("ies"),
	};

	bool IsSupported(const FString& Extension)
	{
		return FUnrealMCPUtils::MatchesExtension(Extension, GIesExtensions, UE_ARRAY_COUNT(GIesExtensions));
	}

	TSharedPtr<FJsonObject> ToJson(const UTextureLightProfile* Texture)
	{
		const FUnrealMCPTextureSettings Settings = FUnrealMCPUtils::ReadTextureSettings(Texture);
		const FUnrealMCPTextureSource Source = FUnrealMCPUtils::ReadTextureSource(Texture);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Texture->GetPathName());
		Payload->SetStringField(TEXT("name"), Texture->GetName());
		FUnrealMCPUtils::AppendTextureSourceJson(Source, Payload, false);
		FUnrealMCPUtils::AppendTextureSettingsJson(Settings, Payload);
		Payload->SetStringField(TEXT("address_x"), FUnrealMCPUtils::TextureAddressToString(Texture->AddressX.GetValue()));
		Payload->SetStringField(TEXT("address_y"), FUnrealMCPUtils::TextureAddressToString(Texture->AddressY.GetValue()));
		Payload->SetNumberField(TEXT("brightness"), Texture->Brightness);
		Payload->SetNumberField(TEXT("texture_multiplier"), Texture->TextureMultiplier);
		Payload->SetArrayField(TEXT("source_files"), FUnrealMCPUtils::StringArrayToJson(FUnrealMCPUtils::TextureSourceFiles(Texture)));
		Payload->SetNumberField(TEXT("imported_size_x"), Texture->GetSizeX());
		Payload->SetNumberField(TEXT("imported_size_y"), Texture->GetSizeY());
		Payload->SetStringField(TEXT("pixel_format"), FUnrealMCPUtils::PixelFormatToString(static_cast<int32>(Texture->GetPixelFormat())));
		return Payload;
	}

	UTextureLightProfile* AsProfile(UObject* Object)
	{
		return Object && Object->GetClass() == UTextureLightProfile::StaticClass() ? static_cast<UTextureLightProfile*>(Object) : nullptr;
	}
}

FUnrealMCPResult FUnrealMCPTextureLightProfileHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("import") || Method == TEXT("reimport"))
	{
		const FUnrealMCPResult Busy = FUnrealMCPUtils::RejectEditorBusy();
		if (!Busy.bOk)
		{
			return Busy;
		}
	}
	if (Method == TEXT("get_info"))
	{
		return HandleGetInfo(Params);
	}
	if (Method == TEXT("set_settings"))
	{
		return HandleSetSettings(Params);
	}
	if (Method == TEXT("import"))
	{
		return HandleImport(Params);
	}
	if (Method == TEXT("reimport"))
	{
		return HandleReimport(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPTextureLightProfileHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureLightProfile* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureLightProfile>(Params, TEXT("NotTextureLightProfile"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_TextureLightProfileHandler::ToJson(Texture));
}

FUnrealMCPResult FUnrealMCPTextureLightProfileHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureLightProfile* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureLightProfile>(Params, TEXT("NotTextureLightProfile"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FUnrealMCPTextureSettings Desired;
	bool bShared = false;
	if (!FUnrealMCPUtils::BuildTextureSettings(Texture, Params, Desired, bShared, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	bool bAddressX = false;
	bool bAddressY = false;
	bool bBrightness = false;
	int32 AddressX = Texture->AddressX.GetValue();
	int32 AddressY = Texture->AddressY.GetValue();
	double Brightness = Texture->Brightness;
	if (!FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_x"), bAddressX, AddressX, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_y"), bAddressY, AddressY, Error)
		|| !FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("brightness"), bBrightness, Brightness, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bShared && !bAddressX && !bAddressY && !bBrightness)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one texture setting is required"));
	}
	if (FUnrealMCPUtils::TextureSettingsEqual(Desired, FUnrealMCPUtils::ReadTextureSettings(Texture))
		&& AddressX == Texture->AddressX.GetValue()
		&& AddressY == Texture->AddressY.GetValue()
		&& FMath::IsNearlyEqual(static_cast<float>(Brightness), Texture->Brightness))
	{
		return FUnrealMCPResult::Ok(_TextureLightProfileHandler::ToJson(Texture));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Texture, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPUtils::ApplyTextureSettings(Texture, Desired);
	Texture->AddressX = static_cast<TextureAddress>(AddressX);
	Texture->AddressY = static_cast<TextureAddress>(AddressY);
	Texture->Brightness = static_cast<float>(Brightness);
	Texture->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _TextureLightProfileHandler::ToJson(Texture));
}

FUnrealMCPResult FUnrealMCPTextureLightProfileHandler::HandleImport(const TSharedPtr<FJsonObject>& Params) const
{
	const FString FileParam = FUnrealMCPUtils::GetStringParam(Params, TEXT("file"));
	FString FileError;
	const FString FullFile = FUnrealMCPUtils::ResolveExistingFile(FileParam, FileError);
	if (FullFile.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FileError);
	}
	const FString Extension = FPaths::GetExtension(FullFile);
	if (!_TextureLightProfileHandler::IsSupported(Extension))
	{
		return FUnrealMCPResult::Error(
			TEXT("UnsupportedFile"),
			FString::Printf(TEXT("Unsupported texture file extension '%s'"), *Extension));
	}

	int32 ColorSpace = 0;
	FString ColorError;
	if (!FUnrealMCPUtils::ReadTextureColorSpace(Params, ColorSpace, ColorError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ColorError);
	}

	FString Code;
	FString Error;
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

	bool bCanceled = false;
	UObject* Created = FUnrealMCPUtils::ImportTextureObject(
		Package,
		Parsed.AssetName,
		FullFile,
		UTextureLightProfile::StaticClass(),
		ColorSpace,
		bCanceled,
		Error);
	UTextureLightProfile* Texture = _TextureLightProfileHandler::AsProfile(Created);
	if (!Texture)
	{
		if (Created)
		{
			FUnrealMCPUtils::DiscardNewAsset(Created);
		}
		bool bRetryCanceled = false;
		FString RetryError;
		Created = FUnrealMCPUtils::ImportTextureObject(
			Package,
			Parsed.AssetName,
			FullFile,
			UTexture2D::StaticClass(),
			ColorSpace,
			bRetryCanceled,
			RetryError);
		Texture = _TextureLightProfileHandler::AsProfile(Created);
		bCanceled = bCanceled || bRetryCanceled;
		if (!RetryError.IsEmpty())
		{
			Error = RetryError;
		}
	}
	if (!Texture)
	{
		if (Created)
		{
			FUnrealMCPUtils::DiscardNewAsset(Created);
			return FUnrealMCPResult::Error(TEXT("NotTextureLightProfile"), TEXT("Imported file did not create a TextureLightProfile"));
		}
		FUnrealMCPUtils::DiscardPackageAssets(Package);
		if (bCanceled)
		{
			return FUnrealMCPResult::Error(TEXT("ImportFailed"), TEXT("Texture import was canceled"));
		}
		if (Error.IsEmpty())
		{
			Error = FString::Printf(TEXT("Failed to import '%s'"), *FullFile);
		}
		return FUnrealMCPResult::Error(TEXT("ImportFailed"), Error);
	}

	FUnrealMCPUtils::RegisterCreatedAsset(Texture);
	FUnrealMCPTextureSettings Settings;
	bool bAnySettings = false;
	if (!FUnrealMCPUtils::BuildTextureSettings(Texture, Params, Settings, bAnySettings, Code, Error))
	{
		FUnrealMCPUtils::DiscardNewAsset(Texture);
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (bAnySettings)
	{
		FUnrealMCPUtils::ApplyTextureSettings(Texture, Settings);
		Texture->PostEditChange();
	}
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _TextureLightProfileHandler::ToJson(Texture), true);
}

FUnrealMCPResult FUnrealMCPTextureLightProfileHandler::HandleReimport(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureLightProfile* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureLightProfile>(Params, TEXT("NotTextureLightProfile"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::ReimportTexture(Texture, Params, _TextureLightProfileHandler::IsSupported, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _TextureLightProfileHandler::ToJson(Texture));
}
