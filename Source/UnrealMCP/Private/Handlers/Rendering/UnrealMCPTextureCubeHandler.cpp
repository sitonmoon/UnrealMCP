#include "Handlers/Rendering/UnrealMCPTextureCubeHandler.h"

#include "Engine/TextureCube.h"
#include "Misc/Paths.h"
#include "Utils/UnrealMCPUtils.h"

namespace _TextureCubeHandler
{
	const TCHAR* GCubeExtensions[] = {
		TEXT("dds"),
	};

	bool IsSupported(const FString& Extension)
	{
		return FUnrealMCPUtils::MatchesExtension(Extension, GCubeExtensions, UE_ARRAY_COUNT(GCubeExtensions));
	}

	TSharedPtr<FJsonObject> ToJson(const UTextureCube* Texture)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Texture->GetPathName());
		Payload->SetStringField(TEXT("name"), Texture->GetName());
		FUnrealMCPUtils::AppendTextureSourceJson(FUnrealMCPUtils::ReadTextureSource(Texture), Payload, true);
		FUnrealMCPUtils::AppendTextureSettingsJson(FUnrealMCPUtils::ReadTextureSettings(Texture), Payload);
		Payload->SetArrayField(TEXT("source_files"), FUnrealMCPUtils::StringArrayToJson(FUnrealMCPUtils::TextureSourceFiles(Texture)));
		Payload->SetNumberField(TEXT("imported_size_x"), Texture->GetSizeX());
		Payload->SetNumberField(TEXT("imported_size_y"), Texture->GetSizeY());
		Payload->SetStringField(TEXT("pixel_format"), FUnrealMCPUtils::PixelFormatToString(static_cast<int32>(Texture->GetPixelFormat())));
		return Payload;
	}

	FUnrealMCPResult Import(const TSharedPtr<FJsonObject>& Params, TFunctionRef<TSharedPtr<FJsonObject>(UTextureCube*)> ToJson)
	{
		const FString FileParam = FUnrealMCPUtils::GetStringParam(Params, TEXT("file"));
		FString FileError;
		const FString FullFile = FUnrealMCPUtils::ResolveExistingFile(FileParam, FileError);
		if (FullFile.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FileError);
		}
		const FString Extension = FPaths::GetExtension(FullFile);
		if (!IsSupported(Extension))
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
			UTextureCube::StaticClass(),
			ColorSpace,
			bCanceled,
			Error);
		UTextureCube* Texture = Created && Created->GetClass() == UTextureCube::StaticClass() ? static_cast<UTextureCube*>(Created) : nullptr;
		if (!Texture)
		{
			if (Created)
			{
				FUnrealMCPUtils::DiscardNewAsset(Created);
				return FUnrealMCPResult::Error(TEXT("NotTextureCube"), TEXT("Imported file did not create a TextureCube"));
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
		return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, ToJson(Texture), true);
	}
}

FUnrealMCPResult FUnrealMCPTextureCubeHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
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

FUnrealMCPResult FUnrealMCPTextureCubeHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureCube* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureCube>(Params, TEXT("NotTextureCube"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_TextureCubeHandler::ToJson(Texture));
}

FUnrealMCPResult FUnrealMCPTextureCubeHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureCube* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureCube>(Params, TEXT("NotTextureCube"), Code, Error);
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
		return FUnrealMCPResult::Ok(_TextureCubeHandler::ToJson(Texture));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Texture, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPUtils::ApplyTextureSettings(Texture, Desired);
	Texture->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _TextureCubeHandler::ToJson(Texture));
}

FUnrealMCPResult FUnrealMCPTextureCubeHandler::HandleImport(const TSharedPtr<FJsonObject>& Params) const
{
	return _TextureCubeHandler::Import(Params, _TextureCubeHandler::ToJson);
}

FUnrealMCPResult FUnrealMCPTextureCubeHandler::HandleReimport(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTextureCube* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTextureCube>(Params, TEXT("NotTextureCube"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::ReimportTexture(Texture, Params, _TextureCubeHandler::IsSupported, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _TextureCubeHandler::ToJson(Texture));
}
