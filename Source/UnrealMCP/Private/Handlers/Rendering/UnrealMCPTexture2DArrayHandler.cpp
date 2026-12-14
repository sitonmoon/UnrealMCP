#include "Handlers/Rendering/UnrealMCPTexture2DArrayHandler.h"

#include "Engine/Texture2D.h"
#include "Engine/Texture2DArray.h"
#include "Misc/Paths.h"
#include "Utils/UnrealMCPUtils.h"

namespace _Texture2DArrayHandler
{
	const TCHAR* GArrayExtensions[] = {
		TEXT("dds"),
	};

	bool IsSupported(const FString& Extension)
	{
		return FUnrealMCPUtils::MatchesExtension(Extension, GArrayExtensions, UE_ARRAY_COUNT(GArrayExtensions));
	}

	TArray<TSharedPtr<FJsonValue>> SourceTexturesJson(const UTexture2DArray* Texture)
	{
		TArray<FString> Paths;
		Paths.Reserve(Texture->SourceTextures.Num());
		for (UTexture2D* Source : Texture->SourceTextures)
		{
			Paths.Add(FUnrealMCPUtils::AssetPathOrEmpty(Source));
		}
		return FUnrealMCPUtils::StringArrayToJson(Paths);
	}

	TSharedPtr<FJsonObject> ToJson(const UTexture2DArray* Texture)
	{
		const FUnrealMCPTextureSource Source = FUnrealMCPUtils::ReadTextureSource(Texture);
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Texture->GetPathName());
		Payload->SetStringField(TEXT("name"), Texture->GetName());
		FUnrealMCPUtils::AppendTextureSourceJson(Source, Payload, true);
		if (!Source.bValid)
		{
			Payload->SetNumberField(TEXT("slice_count"), Texture->GetNumSlices());
		}
		FUnrealMCPUtils::AppendTextureSettingsJson(FUnrealMCPUtils::ReadTextureSettings(Texture), Payload);
		Payload->SetStringField(TEXT("address_x"), FUnrealMCPUtils::TextureAddressToString(Texture->AddressX.GetValue()));
		Payload->SetStringField(TEXT("address_y"), FUnrealMCPUtils::TextureAddressToString(Texture->AddressY.GetValue()));
		Payload->SetStringField(TEXT("address_z"), FUnrealMCPUtils::TextureAddressToString(Texture->AddressZ.GetValue()));
		Payload->SetArrayField(TEXT("source_textures"), SourceTexturesJson(Texture));
		Payload->SetArrayField(TEXT("source_files"), FUnrealMCPUtils::StringArrayToJson(FUnrealMCPUtils::TextureSourceFiles(Texture)));
		Payload->SetNumberField(TEXT("imported_size_x"), Texture->GetSizeX());
		Payload->SetNumberField(TEXT("imported_size_y"), Texture->GetSizeY());
		Payload->SetStringField(TEXT("pixel_format"), FUnrealMCPUtils::PixelFormatToString(static_cast<int32>(Texture->GetPixelFormat())));
		return Payload;
	}

	bool SameSources(const TArray<UTexture2D*>& Current, const TArray<UTexture2D*>& Desired)
	{
		if (Current.Num() != Desired.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < Current.Num(); ++Index)
		{
			if (Current[Index] != Desired[Index])
			{
				return false;
			}
		}
		return true;
	}
}

FUnrealMCPResult FUnrealMCPTexture2DArrayHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("import") || Method == TEXT("reimport") || Method == TEXT("set_sources"))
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
	if (Method == TEXT("set_settings"))
	{
		return HandleSetSettings(Params);
	}
	if (Method == TEXT("set_sources"))
	{
		return HandleSetSources(Params);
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

FUnrealMCPResult FUnrealMCPTexture2DArrayHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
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
	UTexture2DArray* Texture = NewObject<UTexture2DArray>(Package, *Parsed.AssetName, RF_Public | RF_Standalone);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Texture2DArray"));
	}
	Texture->MipGenSettings = TMGS_NoMipmaps;
	FUnrealMCPUtils::RegisterCreatedAsset(Texture);
	return FUnrealMCPUtils::FinishAssetWrite(
		Texture, Params, _Texture2DArrayHandler::ToJson(Texture), true);
}

FUnrealMCPResult FUnrealMCPTexture2DArrayHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTexture2DArray* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTexture2DArray>(Params, TEXT("NotTexture2DArray"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_Texture2DArrayHandler::ToJson(Texture));
}

FUnrealMCPResult FUnrealMCPTexture2DArrayHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTexture2DArray* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTexture2DArray>(Params, TEXT("NotTexture2DArray"), Code, Error);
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
	bool bAddressZ = false;
	int32 AddressX = Texture->AddressX.GetValue();
	int32 AddressY = Texture->AddressY.GetValue();
	int32 AddressZ = Texture->AddressZ.GetValue();
	if (!FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_x"), bAddressX, AddressX, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_y"), bAddressY, AddressY, Error)
		|| !FUnrealMCPUtils::ReadTextureAddress(Params, TEXT("address_z"), bAddressZ, AddressZ, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bShared && !bAddressX && !bAddressY && !bAddressZ)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one texture setting is required"));
	}
	if (FUnrealMCPUtils::TextureSettingsEqual(Desired, FUnrealMCPUtils::ReadTextureSettings(Texture))
		&& AddressX == Texture->AddressX.GetValue()
		&& AddressY == Texture->AddressY.GetValue()
		&& AddressZ == Texture->AddressZ.GetValue())
	{
		return FUnrealMCPResult::Ok(_Texture2DArrayHandler::ToJson(Texture));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Texture, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	FUnrealMCPUtils::ApplyTextureSettings(Texture, Desired);
	Texture->AddressX = static_cast<TextureAddress>(AddressX);
	Texture->AddressY = static_cast<TextureAddress>(AddressY);
	Texture->AddressZ = static_cast<TextureAddress>(AddressZ);
	Texture->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _Texture2DArrayHandler::ToJson(Texture));
}

FUnrealMCPResult FUnrealMCPTexture2DArrayHandler::HandleSetSources(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTexture2DArray* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTexture2DArray>(Params, TEXT("NotTexture2DArray"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Params.IsValid() || !Params->HasField(TEXT("textures")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("textures is required"));
	}
	const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
	if (!Params->TryGetArrayField(TEXT("textures"), Values) || !Values)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("textures must be an array of Texture2D paths"));
	}
	if (Values->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("textures must contain at least one Texture2D"));
	}
	if (Values->Num() > MAX_ARRAY_SLICES)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("textures cannot contain more than %d entries"), MAX_ARRAY_SLICES));
	}

	TArray<UTexture2D*> Sources;
	Sources.Reserve(Values->Num());
	for (const TSharedPtr<FJsonValue>& Value : *Values)
	{
		FString Path;
		if (!Value.IsValid() || Value->Type != EJson::String || !Value->TryGetString(Path) || Path.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("textures must be an array of Texture2D paths"));
		}
		FString LoadError;
		UObject* Object = FUnrealMCPUtils::LoadAsset(Path, LoadError);
		if (!Object)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), LoadError);
		}
		if (Object->GetClass() != UTexture2D::StaticClass())
		{
			return FUnrealMCPResult::Error(TEXT("NotTexture2D"), FString::Printf(TEXT("Asset '%s' is not a Texture2D"), *Path));
		}
		Sources.Add(static_cast<UTexture2D*>(Object));
	}
	if (_Texture2DArrayHandler::SameSources(Texture->SourceTextures, Sources))
	{
		return FUnrealMCPResult::Ok(_Texture2DArrayHandler::ToJson(Texture));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Texture, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const TArray<UTexture2D*> Previous = Texture->SourceTextures;
	Texture->SourceTextures = Sources;
	if (!Texture->UpdateSourceFromSourceTextures(false))
	{
		Texture->SourceTextures = Previous;
		return FUnrealMCPResult::Error(TEXT("SourceIncompatible"), TEXT("Source textures are not compatible"));
	}
	Texture->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _Texture2DArrayHandler::ToJson(Texture));
}

FUnrealMCPResult FUnrealMCPTexture2DArrayHandler::HandleImport(const TSharedPtr<FJsonObject>& Params) const
{
	const FString FileParam = FUnrealMCPUtils::GetStringParam(Params, TEXT("file"));
	FString FileError;
	const FString FullFile = FUnrealMCPUtils::ResolveExistingFile(FileParam, FileError);
	if (FullFile.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FileError);
	}
	const FString Extension = FPaths::GetExtension(FullFile);
	if (!_Texture2DArrayHandler::IsSupported(Extension))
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
		UTexture2DArray::StaticClass(),
		ColorSpace,
		bCanceled,
		Error);
	UTexture2DArray* Texture = Created && Created->GetClass() == UTexture2DArray::StaticClass() ? static_cast<UTexture2DArray*>(Created) : nullptr;
	if (!Texture)
	{
		if (Created)
		{
			FUnrealMCPUtils::DiscardNewAsset(Created);
			return FUnrealMCPResult::Error(TEXT("NotTexture2DArray"), TEXT("Imported file did not create a Texture2DArray"));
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
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _Texture2DArrayHandler::ToJson(Texture), true);
}

FUnrealMCPResult FUnrealMCPTexture2DArrayHandler::HandleReimport(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UTexture2DArray* Texture = FUnrealMCPUtils::LoadExactClassAsset<UTexture2DArray>(Params, TEXT("NotTexture2DArray"), Code, Error);
	if (!Texture)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!FUnrealMCPUtils::ReimportTexture(Texture, Params, _Texture2DArrayHandler::IsSupported, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Texture, Params, _Texture2DArrayHandler::ToJson(Texture));
}
