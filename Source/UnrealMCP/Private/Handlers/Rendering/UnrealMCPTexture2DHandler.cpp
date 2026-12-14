#include "Handlers/Rendering/UnrealMCPTexture2DHandler.h"

#include "Engine/Texture2D.h"
#include "HAL/FileManager.h"
#include "Internationalization/Regex.h"
#include "Misc/PackageName.h"
#include "Utils/UnrealMCPUtils.h"

namespace _Texture2DHandler
{
	const TCHAR* GImageExtensions[] = {
		TEXT("bmp"),
		TEXT("pcx"),
		TEXT("tga"),
		TEXT("float"),
		TEXT("psd"),
		TEXT("png"),
		TEXT("jpg"),
		TEXT("jpeg"),
		TEXT("exr"),
		TEXT("tif"),
		TEXT("tiff"),
		TEXT("hdr"),
		TEXT("dds"),
	};

	bool IsSupportedImageExtension(const FString& Extension)
	{
		return FUnrealMCPUtils::MatchesExtension(Extension, GImageExtensions, UE_ARRAY_COUNT(GImageExtensions));
	}

	bool ParseUdimSuffix(const FString& Name, FString& OutPrefix, int32& OutIndex)
	{
		const FString Pattern = TEXT("(.+?)[._](\\d{4})$");
		FRegexPattern RegexPattern(Pattern);
		FRegexMatcher Matcher(RegexPattern, Name);
		if (!Matcher.FindNext())
		{
			return false;
		}
		OutPrefix = Matcher.GetCaptureGroup(1);
		OutIndex = FCString::Atoi(*Matcher.GetCaptureGroup(2));
		return OutIndex >= 1001 && !OutPrefix.IsEmpty();
	}

	bool UdimReplacesExisting(const FString& FullFile, const FString& PackageName, FString& OutExistingPackage)
	{
		FString FilePrefix;
		int32 FileIndex = INDEX_NONE;
		if (!ParseUdimSuffix(FPaths::GetBaseFilename(FullFile), FilePrefix, FileIndex))
		{
			return false;
		}
		const FString Directory = FPaths::GetPath(FullFile);
		const FString Extension = FPaths::GetExtension(FullFile, true);
		const FString Filter = (Directory / FilePrefix) + TEXT("*") + Extension;
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *Filter, true, false);
		int32 PageCount = 0;
		for (const FString& FileName : Files)
		{
			FString PagePrefix;
			int32 PageIndex = INDEX_NONE;
			if (ParseUdimSuffix(FPaths::GetBaseFilename(FileName), PagePrefix, PageIndex)
				&& PagePrefix == FilePrefix)
			{
				++PageCount;
			}
		}
		if (PageCount < 2)
		{
			return false;
		}
		FString PackagePrefix;
		int32 PackageIndex = INDEX_NONE;
		if (!ParseUdimSuffix(PackageName, PackagePrefix, PackageIndex) || PackageIndex != FileIndex)
		{
			return false;
		}
		if (!PackagePrefix.EndsWith(FilePrefix))
		{
			return false;
		}
		if (FindPackage(nullptr, *PackagePrefix) || FPackageName::DoesPackageExist(PackagePrefix))
		{
			OutExistingPackage = PackagePrefix;
			return true;
		}
		return false;
	}

	TSharedPtr<FJsonObject> TextureToJson(const UTexture2D* Texture)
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
		Payload->SetArrayField(TEXT("source_files"), FUnrealMCPUtils::StringArrayToJson(FUnrealMCPUtils::TextureSourceFiles(Texture)));
		Payload->SetNumberField(TEXT("imported_size_x"), Texture->GetSizeX());
		Payload->SetNumberField(TEXT("imported_size_y"), Texture->GetSizeY());
		Payload->SetStringField(TEXT("pixel_format"), FUnrealMCPUtils::PixelFormatToString(static_cast<int32>(Texture->GetPixelFormat())));
		return Payload;
	}

	bool BuildDesired(
		const UTexture2D* Texture,
		const TSharedPtr<FJsonObject>& Params,
		FUnrealMCPTextureSettings& OutDesired,
		int32& OutAddressX,
		int32& OutAddressY,
		bool& bAny,
		FString& OutCode,
		FString& OutError)
	{
		bool bShared = false;
		if (!FUnrealMCPUtils::BuildTextureSettings(Texture, Params, OutDesired, bShared, OutCode, OutError))
		{
			return false;
		}
		bool bAddressX = false;
		bool bAddressY = false;
		OutAddressX = Texture->AddressX.GetValue();
		OutAddressY = Texture->AddressY.GetValue();
		if (!FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_x"), bAddressX, OutAddressX, OutError)
			|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_y"), bAddressY, OutAddressY, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		bAny = bShared || bAddressX || bAddressY;
		return true;
	}
}

FUnrealMCPResult FUnrealMCPTexture2DHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("import") || Method == TEXT("reimport"))
	{
		const FUnrealMCPResult Busy = FUnrealMCPUtils::RejectEditorBusy();
		if (!Busy.bOk)
		{
			return Busy;
		}
	}
	if (Method == TEXT("create"))
	{
		return HandleCreate(Params);
	}
	if (Method == TEXT("get_info"))
	{
		return HandleGetInfo(Params);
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

FUnrealMCPResult FUnrealMCPTexture2DHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	bool bPresentX = false;
	bool bPresentY = false;
	int32 SizeX = 0;
	int32 SizeY = 0;
	FString ParamError;
	if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("size_x"), bPresentX, SizeX, ParamError)
		|| !FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("size_y"), bPresentY, SizeY, ParamError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), ParamError);
	}
	SizeX = bPresentX ? SizeX : 4;
	SizeY = bPresentY ? SizeY : 4;
	if (SizeX < 1 || SizeX > 4096 || SizeY < 1 || SizeY > 4096)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("size_x"));
		Details->SetNumberField(TEXT("min"), 1);
		Details->SetNumberField(TEXT("max"), 4096);
		Details->SetNumberField(TEXT("got_x"), SizeX);
		Details->SetNumberField(TEXT("got_y"), SizeY);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("size_x and size_y must be from 1 to 4096"),
			Details);
	}

	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(
		FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		if (Code == TEXT("AlreadyExists"))
		{
			Code = TEXT("AssetExists");
		}
		return FUnrealMCPResult::Error(Code, Error);
	}
	UTexture2D* Texture = NewObject<UTexture2D>(Package, *Parsed.AssetName, RF_Public | RF_Standalone);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Texture2D"));
	}
	TArray<uint8> Pixels;
	Pixels.SetNumZeroed(SizeX * SizeY * 4);
	Texture->Source.Init(SizeX, SizeY, 1, 1, TSF_BGRA8, Pixels.GetData());
	Texture->MipGenSettings = TMGS_NoMipmaps;
	Texture->SRGB = true;
	Texture->UpdateResource();
	FUnrealMCPUtils::RegisterCreatedAsset(Texture);
	return FUnrealMCPUtils::FinishAssetWrite(
		Texture, Params, _Texture2DHandler::TextureToJson(Texture), true);
}

FUnrealMCPResult FUnrealMCPTexture2DHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTexture2D* Texture = FUnrealMCPUtils::LoadExactAsset<UTexture2D>(Params, TEXT("NotTexture2D"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_Texture2DHandler::TextureToJson(Texture));
}

FUnrealMCPResult FUnrealMCPTexture2DHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTexture2D* Texture = FUnrealMCPUtils::LoadExactAsset<UTexture2D>(Params, TEXT("NotTexture2D"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FUnrealMCPTextureSettings Desired;
	int32 AddressX = 0;
	int32 AddressY = 0;
	bool bAny = false;
	if (!_Texture2DHandler::BuildDesired(Texture, Params, Desired, AddressX, AddressY, bAny, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!bAny)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one texture setting is required"));
	}

	if (FUnrealMCPUtils::TextureSettingsEqual(Desired, FUnrealMCPUtils::ReadTextureSettings(Texture))
		&& AddressX == Texture->AddressX.GetValue()
		&& AddressY == Texture->AddressY.GetValue())
	{
		return FUnrealMCPResult::Ok(_Texture2DHandler::TextureToJson(Texture));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Texture, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::ApplyTextureSettings(Texture, Desired);
	Texture->AddressX = static_cast<TextureAddress>(AddressX);
	Texture->AddressY = static_cast<TextureAddress>(AddressY);
	Texture->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _Texture2DHandler::TextureToJson(Texture));
}

FUnrealMCPResult FUnrealMCPTexture2DHandler::HandleImport(const TSharedPtr<FJsonObject>& Params) const
{
	const FString FileParam = FUnrealMCPUtils::GetStringParam(Params, TEXT("file"));
	FString FileError;
	const FString FullFile = FUnrealMCPUtils::ResolveExistingFile(FileParam, FileError);
	if (FullFile.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FileError);
	}
	const FString Extension = FPaths::GetExtension(FullFile);
	if (!_Texture2DHandler::IsSupportedImageExtension(Extension))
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
			if (!FUnrealMCPUtils::GetBoolParam(Params, TEXT("replace"), false))
			{
				return FUnrealMCPResult::Error(
					TEXT("AssetExists"),
					FString::Printf(
						TEXT("Texture already exists: %s. Pass replace=true to reimport it."),
						*Parsed.ObjectPath));
			}

			UTexture2D* Existing = FUnrealMCPUtils::LoadExactAsset<UTexture2D>(Params, TEXT("WrongClass"), Code, Error);
			if (!Existing)
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
			if (!FUnrealMCPUtils::ReimportTexture(
					Existing,
					Params,
					&_Texture2DHandler::IsSupportedImageExtension,
					Code,
					Error))
			{
				return FUnrealMCPResult::Error(Code, Error);
			}

			FUnrealMCPTextureSettings Desired;
			int32 AddressX = 0;
			int32 AddressY = 0;
			bool bAny = false;
			if (!_Texture2DHandler::BuildDesired(Existing, Params, Desired, AddressX, AddressY, bAny, Code, Error))
			{
				return FUnrealMCPResult::Error(Code, Error);
			}
			if (bAny)
			{
				FUnrealMCPUtils::ApplyTextureSettings(Existing, Desired);
				Existing->AddressX = static_cast<TextureAddress>(AddressX);
				Existing->AddressY = static_cast<TextureAddress>(AddressY);
				Existing->PostEditChange();
			}
			return FUnrealMCPUtils::FinishAssetWrite(Existing, Params, _Texture2DHandler::TextureToJson(Existing));
		}
		return FUnrealMCPResult::Error(Code, Error);
	}

	FString UdimPackage;
	if (_Texture2DHandler::UdimReplacesExisting(FullFile, Parsed.PackageName, UdimPackage))
	{
		return FUnrealMCPResult::Error(
			TEXT("AssetExists"),
			FString::Printf(TEXT("UDIM import would replace existing package '%s'"), *UdimPackage));
	}

	bool bCanceled = false;
	UObject* Created = FUnrealMCPUtils::ImportTextureObject(
		Package,
		Parsed.AssetName,
		FullFile,
		UTexture2D::StaticClass(),
		ColorSpace,
		bCanceled,
		Error);
	UTexture2D* Texture = Cast<UTexture2D>(Created);
	if (!Texture)
	{
		if (Created)
		{
			FUnrealMCPUtils::DiscardNewAsset(Created);
			return FUnrealMCPResult::Error(TEXT("NotTexture2D"), TEXT("Imported file did not create a Texture2D"));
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

	FUnrealMCPTextureSettings Desired;
	int32 AddressX = 0;
	int32 AddressY = 0;
	bool bAny = false;
	if (!_Texture2DHandler::BuildDesired(Texture, Params, Desired, AddressX, AddressY, bAny, Code, Error))
	{
		FUnrealMCPUtils::DiscardNewAsset(Texture);
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (bAny)
	{
		FUnrealMCPUtils::ApplyTextureSettings(Texture, Desired);
		Texture->AddressX = static_cast<TextureAddress>(AddressX);
		Texture->AddressY = static_cast<TextureAddress>(AddressY);
		Texture->PostEditChange();
	}
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _Texture2DHandler::TextureToJson(Texture), true);
}

FUnrealMCPResult FUnrealMCPTexture2DHandler::HandleReimport(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTexture2D* Texture = FUnrealMCPUtils::LoadExactAsset<UTexture2D>(Params, TEXT("NotTexture2D"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::ReimportTexture(Texture, Params, _Texture2DHandler::IsSupportedImageExtension, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _Texture2DHandler::TextureToJson(Texture));
}
