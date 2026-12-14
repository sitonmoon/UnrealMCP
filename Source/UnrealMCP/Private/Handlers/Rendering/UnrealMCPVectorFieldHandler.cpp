#include "Handlers/Rendering/UnrealMCPVectorFieldHandler.h"

#include "EditorFramework/AssetImportData.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Utils/UnrealMCPUtils.h"
#include "VectorField/VectorField.h"
#include "VectorField/VectorFieldAnimated.h"
#include "VectorField/VectorFieldStatic.h"

namespace _VectorFieldHandler
{
	int64 PackageFileSize(const UObject* Asset)
	{
		const UPackage* Package = Asset ? Asset->GetOutermost() : nullptr;
		if (!Package)
		{
			return -1;
		}
		const FString Filename = FPackageName::LongPackageNameToFilename(
			Package->GetName(), FPackageName::GetAssetPackageExtension());
		return IFileManager::Get().FileSize(*Filename);
	}

	TSharedPtr<FJsonObject> BoundsJson(const FBox& Bounds)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetObjectField(TEXT("min"), FUnrealMCPUtils::VectorToJson(Bounds.Min));
		Json->SetObjectField(TEXT("max"), FUnrealMCPUtils::VectorToJson(Bounds.Max));
		return Json;
	}

	void AddCommon(const UVectorField* VectorField, TSharedPtr<FJsonObject>& Payload)
	{
		Payload->SetStringField(TEXT("path"), VectorField->GetPathName());
		Payload->SetStringField(TEXT("name"), VectorField->GetName());
		Payload->SetStringField(TEXT("class"), VectorField->GetClass()->GetName());
		Payload->SetStringField(
			TEXT("type"),
			VectorField->IsA<UVectorFieldStatic>()
				? TEXT("static")
				: (VectorField->IsA<UVectorFieldAnimated>() ? TEXT("animated") : TEXT("other")));
		Payload->SetNumberField(TEXT("intensity"), VectorField->Intensity);
		Payload->SetObjectField(TEXT("bounds"), BoundsJson(VectorField->Bounds));
		Payload->SetNumberField(TEXT("package_file_size"), static_cast<double>(PackageFileSize(VectorField)));
	}
}

FUnrealMCPResult FUnrealMCPVectorFieldHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info"))
	{
		return HandleGetInfo(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPVectorFieldHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Exact asset path is required"));
	}
	FString Error;
	UObject* Object = FUnrealMCPUtils::LoadAsset(Path, Error);
	if (!Object)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	UVectorField* VectorField = Cast<UVectorField>(Object);
	if (!VectorField)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotVectorField"),
			FString::Printf(TEXT("Asset '%s' is not a Vector Field"), *Path));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	_VectorFieldHandler::AddCommon(VectorField, Payload);

	if (UVectorFieldStatic* Static = Cast<UVectorFieldStatic>(VectorField))
	{
		Payload->SetNumberField(TEXT("size_x"), Static->SizeX);
		Payload->SetNumberField(TEXT("size_y"), Static->SizeY);
		Payload->SetNumberField(TEXT("size_z"), Static->SizeZ);
		Payload->SetNumberField(
			TEXT("sample_count"),
			static_cast<double>(Static->SizeX) * static_cast<double>(Static->SizeY) * static_cast<double>(Static->SizeZ));
		Payload->SetBoolField(TEXT("allow_cpu_access"), Static->bAllowCPUAccess);
#if WITH_EDITORONLY_DATA
		if (Static->AssetImportData)
		{
			const TArray<FString> Files = Static->AssetImportData->ExtractFilenames();
			Payload->SetArrayField(TEXT("source_files"), FUnrealMCPUtils::StringArrayToJson(Files));
			Payload->SetStringField(TEXT("source_file"), Files.Num() > 0 ? Files[0] : FString());
		}
		else
		{
			Payload->SetArrayField(TEXT("source_files"), TArray<TSharedPtr<FJsonValue>>());
			Payload->SetStringField(TEXT("source_file"), FString());
		}
#else
		Payload->SetArrayField(TEXT("source_files"), TArray<TSharedPtr<FJsonValue>>());
		Payload->SetStringField(TEXT("source_file"), FString());
#endif
	}
	else if (UVectorFieldAnimated* Animated = Cast<UVectorFieldAnimated>(VectorField))
	{
		Payload->SetStringField(TEXT("texture"), FUnrealMCPUtils::AssetPathOrEmpty(Animated->Texture));
		if (const UEnum* ConstructionOp = StaticEnum<EVectorFieldConstructionOp>())
		{
			Payload->SetStringField(
				TEXT("construction_op"),
				ConstructionOp->GetNameStringByValue(Animated->ConstructionOp.GetValue()));
		}
		Payload->SetNumberField(TEXT("volume_size_x"), Animated->VolumeSizeX);
		Payload->SetNumberField(TEXT("volume_size_y"), Animated->VolumeSizeY);
		Payload->SetNumberField(TEXT("volume_size_z"), Animated->VolumeSizeZ);
		Payload->SetNumberField(TEXT("sub_images_x"), Animated->SubImagesX);
		Payload->SetNumberField(TEXT("sub_images_y"), Animated->SubImagesY);
		Payload->SetNumberField(TEXT("frame_count"), Animated->FrameCount);
		Payload->SetNumberField(TEXT("frames_per_second"), Animated->FramesPerSecond);
		Payload->SetBoolField(TEXT("loop"), Animated->bLoop != 0);
		Payload->SetStringField(TEXT("noise_field"), FUnrealMCPUtils::AssetPathOrEmpty(Animated->NoiseField));
		Payload->SetNumberField(TEXT("noise_scale"), Animated->NoiseScale);
		Payload->SetNumberField(TEXT("noise_max"), Animated->NoiseMax);
	}

	return FUnrealMCPResult::Ok(Payload);
}
