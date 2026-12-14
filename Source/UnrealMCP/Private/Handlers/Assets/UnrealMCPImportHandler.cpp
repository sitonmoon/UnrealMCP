#include "Handlers/Assets/UnrealMCPImportHandler.h"

#include "Utils/UnrealMCPUtils.h"

#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "EditorReimportHandler.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Factories/FbxFactory.h"
#include "Factories/FbxImportUI.h"
#include "Factories/FbxSkeletalMeshImportData.h"
#include "Factories/FbxStaticMeshImportData.h"
#include "Misc/PackageName.h"
#include "Sound/SoundWave.h"

namespace _ImportHandler
{
	struct FTarget
	{
		FString FullFile;
		FUnrealMCPAssetPath Parsed;
		bool bReplace = false;
		bool bSave = true;
		UObject* Existing = nullptr;
	};

	FUnrealMCPResult Prepare(const TSharedPtr<FJsonObject>& Params, FTarget& OutTarget)
	{
		FString FileError;
		const FString File = FUnrealMCPUtils::ResolveExistingFile(
			FUnrealMCPUtils::GetStringParam(Params, TEXT("file")),
			FileError);
		if (File.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FileError);
		}

		const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
		if (Path.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("path is required"));
		}
		FString ParseError;
		if (!FUnrealMCPUtils::ParseAssetPath(Path, OutTarget.Parsed, ParseError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidPath"), ParseError);
		}

		OutTarget.FullFile = File;
		OutTarget.bReplace = FUnrealMCPUtils::GetBoolParam(Params, TEXT("replace"), false);
		OutTarget.bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);

		if (FPackageName::DoesPackageExist(OutTarget.Parsed.PackageName))
		{
			if (!OutTarget.bReplace)
			{
				return FUnrealMCPResult::Error(
					TEXT("AssetExists"),
					FString::Printf(
						TEXT("Asset already exists: %s. Pass replace=true to overwrite it."),
						*OutTarget.Parsed.ObjectPath));
			}
			FString LoadError;
			OutTarget.Existing = FUnrealMCPUtils::LoadAssetRaw(OutTarget.Parsed.ObjectPath, LoadError);
			if (!OutTarget.Existing)
			{
				FString LookupError;
				TArray<FString> Suggestions;
				FUnrealMCPUtils::FindAssetData(OutTarget.Parsed.ObjectPath, LookupError, Suggestions);
				return FUnrealMCPResult::Error(
					TEXT("AssetNotFound"),
					LoadError,
					FUnrealMCPUtils::AssetNotFoundDetails(OutTarget.Parsed.ObjectPath, Suggestions));
			}
			FString CheckoutError;
			if (!FUnrealMCPUtils::CheckoutPackage(OutTarget.Existing->GetOutermost(), CheckoutError))
			{
				return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), CheckoutError);
			}
		}
		return FUnrealMCPResult::Ok();
	}

	FUnrealMCPResult Run(
		const TSharedPtr<FJsonObject>& Params,
		UFactory* Factory,
		UObject* Options,
		UClass* ExpectedClass)
	{
		FTarget Target;
		const FUnrealMCPResult Prepared = Prepare(Params, Target);
		if (!Prepared.bOk)
		{
			return Prepared;
		}

		const TSet<FString> Before = FUnrealMCPUtils::SnapshotFolderAssets(Target.Parsed.PackagePath);
		FUnrealMCPImportResult ImportResult;
		FString Code;
		FString Error;
		if (!FUnrealMCPUtils::ImportAssetFile(
				Target.FullFile,
				Target.Parsed.PackagePath,
				Target.Parsed.AssetName,
				Factory,
				Options,
				Target.bReplace,
				ImportResult,
				Code,
				Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}

		TArray<FString> Imported = ImportResult.ImportedObjectPaths;
		const TSet<FString> After = FUnrealMCPUtils::SnapshotFolderAssets(Target.Parsed.PackagePath);
		for (const FString& ObjectPath : After)
		{
			if (!Before.Contains(ObjectPath))
			{
				Imported.AddUnique(ObjectPath);
			}
		}
		if (Target.Existing)
		{
			Imported.AddUnique(Target.Existing->GetPathName());
		}

		FString Primary;
		for (const FString& ObjectPath : Imported)
		{
			UObject* Object = LoadObject<UObject>(nullptr, *ObjectPath);
			if (!Object)
			{
				continue;
			}
			if (!ExpectedClass || Object->IsA(ExpectedClass))
			{
				Primary = ObjectPath;
				break;
			}
		}
		if (Primary.IsEmpty())
		{
			return FUnrealMCPResult::Error(
				TEXT("WrongClass"),
				FString::Printf(
					TEXT("The importer did not create a %s for '%s'"),
					*ExpectedClass->GetName(),
					*Target.FullFile));
		}

		int32 Created = 0;
		int32 Replaced = 0;
		for (const FString& ObjectPath : Imported)
		{
			const bool bWasExisting =
				Before.Contains(ObjectPath)
				|| (Target.Existing && ObjectPath == Target.Existing->GetPathName());
			if (!FUnrealMCPUtils::SaveImportedObject(ObjectPath, Target.bSave, bWasExisting, Code, Error))
			{
				return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("SaveFailed") : Code, Error);
			}
			if (bWasExisting)
			{
				++Replaced;
			}
			else
			{
				++Created;
			}
		}

		UObject* PrimaryObject = LoadObject<UObject>(nullptr, *Primary);
		TArray<TSharedPtr<FJsonValue>> ImportedJson;
		for (const FString& ObjectPath : Imported)
		{
			ImportedJson.Add(MakeShared<FJsonValueString>(ObjectPath));
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetArrayField(TEXT("imported"), ImportedJson);
		Payload->SetStringField(TEXT("primary"), Primary);
		Payload->SetStringField(TEXT("class"), PrimaryObject ? PrimaryObject->GetClass()->GetName() : FString());
		Payload->SetNumberField(TEXT("created"), Created);
		Payload->SetNumberField(TEXT("replaced"), Replaced);
		Payload->SetStringField(TEXT("source_file"), Target.FullFile);
		Payload->SetBoolField(TEXT("save_requested"), Target.bSave);
		Payload->SetBoolField(TEXT("saved"), Target.bSave);
		Payload->SetBoolField(
			TEXT("dirty"),
			PrimaryObject && PrimaryObject->GetOutermost()
				&& PrimaryObject->GetOutermost()->IsDirty());
		return FUnrealMCPResult::Ok(Payload);
	}
}

FUnrealMCPResult FUnrealMCPImportHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	const bool bMutating =
		Method == TEXT("file") || Method == TEXT("fbx") || Method == TEXT("audio") || Method == TEXT("reimport");
	if (bMutating && FUnrealMCPUtils::IsPlayActive())
	{
		return FUnrealMCPResult::Error(
			TEXT("EditorInPlay"), TEXT("Play In Editor or Simulate In Editor is in progress"));
	}
	if (Method == TEXT("file"))
	{
		return HandleFile(Params);
	}
	if (Method == TEXT("fbx"))
	{
		return HandleFbx(Params);
	}
	if (Method == TEXT("audio"))
	{
		return HandleAudio(Params);
	}
	if (Method == TEXT("reimport"))
	{
		return HandleReimport(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPImportHandler::HandleFile(const TSharedPtr<FJsonObject>& Params) const
{
	return _ImportHandler::Run(Params, nullptr, nullptr, nullptr);
}

FUnrealMCPResult FUnrealMCPImportHandler::HandleFbx(const TSharedPtr<FJsonObject>& Params) const
{
	FString FileError;
	const FString File = FUnrealMCPUtils::ResolveExistingFile(
		FUnrealMCPUtils::GetStringParam(Params, TEXT("file")),
		FileError);
	if (File.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FileError);
	}
	if (!FPaths::GetExtension(File).Equals(TEXT("fbx"), ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(TEXT("UnsupportedFile"), TEXT("FBX import requires an .fbx file"));
	}

	const FString Kind = FUnrealMCPUtils::GetStringParam(Params, TEXT("kind"), TEXT("static_mesh")).ToLower();
	if (Kind != TEXT("static_mesh") && Kind != TEXT("skeletal_mesh") && Kind != TEXT("animation"))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("kind must be static_mesh, skeletal_mesh, or animation"));
	}

	USkeleton* Skeleton = nullptr;
	const FString SkeletonPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("skeleton"));
	if (!SkeletonPath.IsEmpty())
	{
		FString SkeletonError;
		Skeleton = FUnrealMCPUtils::LoadAssetOfClass<USkeleton>(SkeletonPath, SkeletonError);
		if (!Skeleton)
		{
			return FUnrealMCPResult::Error(TEXT("NotSkeleton"), SkeletonError);
		}
	}
	if (Kind == TEXT("animation") && !Skeleton)
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("skeleton"));
		Details->SetStringField(
			TEXT("hint"),
			TEXT("Pass skeleton=/Game/.../SK_..., or import the skeletal mesh first; only kind=animation needs it."));
		return FUnrealMCPResult::Error(
			TEXT("SkeletonRequired"), TEXT("animation import requires a Skeleton"), Details);
	}

	UFbxImportUI* ImportUI = NewObject<UFbxImportUI>();
	ImportUI->bAutomatedImportShouldDetectType = false;
	ImportUI->bIsObjImport = false;
	ImportUI->bImportMaterials = FUnrealMCPUtils::GetBoolParam(Params, TEXT("import_materials"), true);
	ImportUI->bImportTextures = FUnrealMCPUtils::GetBoolParam(Params, TEXT("import_textures"), true);
	ImportUI->Skeleton = Skeleton;

	int32 Lods = 0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("lods"), 0, 0, 8, Lods, ParamReadError0))
	{
		return ParamReadError0;
	}
	if (Lods > 0)
	{
		ImportUI->LodNumber = Lods;
		ImportUI->MinimumLodNumber = 0;
	}

	UClass* ExpectedClass = nullptr;
	if (Kind == TEXT("static_mesh"))
	{
		ImportUI->bImportMesh = true;
		ImportUI->MeshTypeToImport = FBXIT_StaticMesh;
		ImportUI->StaticMeshImportData->bCombineMeshes =
			FUnrealMCPUtils::GetBoolParam(Params, TEXT("combine_meshes"), false);
		ImportUI->StaticMeshImportData->bGenerateLightmapUVs =
			FUnrealMCPUtils::GetBoolParam(Params, TEXT("generate_lightmap_uvs"), true);
		ImportUI->StaticMeshImportData->bAutoGenerateCollision =
			FUnrealMCPUtils::GetBoolParam(Params, TEXT("auto_collision"), false);
		ImportUI->StaticMeshImportData->bImportMeshLODs = Lods > 0;
		ExpectedClass = UStaticMesh::StaticClass();
	}
	else if (Kind == TEXT("skeletal_mesh"))
	{
		ImportUI->bImportMesh = true;
		ImportUI->bImportAnimations = FUnrealMCPUtils::GetBoolParam(Params, TEXT("animations"), false);
		ImportUI->MeshTypeToImport = FBXIT_SkeletalMesh;
		ImportUI->SkeletalMeshImportData->bImportMeshLODs = Lods > 0;
		ImportUI->SkeletalMeshImportData->bImportMorphTargets = true;
		ExpectedClass = USkeletalMesh::StaticClass();
	}
	else
	{
		ImportUI->bImportMesh = false;
		ImportUI->bImportAnimations = true;
		ImportUI->MeshTypeToImport = FBXIT_Animation;
		ImportUI->OverrideAnimationName = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation_name"));
		ExpectedClass = UAnimSequence::StaticClass();
	}

	UFbxFactory* Factory = NewObject<UFbxFactory>();
	Factory->ImportUI = ImportUI;
	return _ImportHandler::Run(Params, Factory, ImportUI, ExpectedClass);
}

FUnrealMCPResult FUnrealMCPImportHandler::HandleAudio(const TSharedPtr<FJsonObject>& Params) const
{
	FString FileError;
	const FString File = FUnrealMCPUtils::ResolveExistingFile(
		FUnrealMCPUtils::GetStringParam(Params, TEXT("file")),
		FileError);
	if (File.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FileError);
	}
	if (!FPaths::GetExtension(File).Equals(TEXT("wav"), ESearchCase::IgnoreCase))
	{
		return FUnrealMCPResult::Error(TEXT("UnsupportedFile"), TEXT("audio import requires a .wav file"));
	}

	const FUnrealMCPResult Imported = _ImportHandler::Run(Params, nullptr, nullptr, USoundWave::StaticClass());
	if (!Imported.bOk)
	{
		return Imported;
	}

	USoundWave* Wave = Cast<USoundWave>(LoadObject<UObject>(
		nullptr,
		*Imported.Payload->GetStringField(TEXT("primary"))));
	if (!Wave)
	{
		return FUnrealMCPResult::Error(TEXT("WrongClass"), TEXT("Imported asset is not a SoundWave"));
	}

	bool bChanged = false;
	if (Params->HasField(TEXT("looping")))
	{
		Wave->Modify();
		Wave->bLooping = FUnrealMCPUtils::GetBoolParam(Params, TEXT("looping"), false);
		bChanged = true;
	}
	if (Params->HasField(TEXT("compression_quality")))
	{
		int32 CompressionQuality = 40;
		FUnrealMCPResult QualityError;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("compression_quality"), 40, 0, 100, CompressionQuality, QualityError))
		{
			return QualityError;
		}
		Wave->Modify();
		Wave->CompressionQuality = CompressionQuality;
		bChanged = true;
	}
	if (bChanged)
	{
		Wave->PostEditChange();
		FString SaveError;
		FString SaveCode;
		if (!FUnrealMCPUtils::CheckoutAndSave(
				Wave,
				FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true),
				SaveError,
				&SaveCode))
		{
			return FUnrealMCPResult::Error(SaveCode.IsEmpty() ? TEXT("SaveFailed") : SaveCode, SaveError);
		}
	}
	Imported.Payload->SetBoolField(TEXT("settings_applied"), bChanged);
	return Imported;
}

FUnrealMCPResult FUnrealMCPImportHandler::HandleReimport(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	UObject* Asset = FUnrealMCPUtils::LoadAssetRaw(Path, Error);
	if (!Asset)
	{
		FString LookupError;
		TArray<FString> Suggestions;
		FUnrealMCPUtils::FindAssetData(Path, LookupError, Suggestions);
		return FUnrealMCPResult::Error(
			TEXT("AssetNotFound"),
			Error,
			FUnrealMCPUtils::AssetNotFoundDetails(Path, Suggestions));
	}

	FString Preferred;
	const FString File = FUnrealMCPUtils::GetStringParam(Params, TEXT("file"));
	if (!File.IsEmpty())
	{
		Preferred = FUnrealMCPUtils::ResolveExistingFile(File, Error);
		if (Preferred.IsEmpty())
		{
			return FUnrealMCPResult::Error(TEXT("SourceFileMissing"), Error);
		}
	}

	FUnrealMCPCheckoutGuard CheckoutGuard;
	if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error, &CheckoutGuard))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	if (!FReimportManager::Instance()->Reimport(
			Asset,
			false,
			false,
			Preferred,
			nullptr,
			INDEX_NONE,
			false,
			true))
	{
		return FUnrealMCPResult::Error(TEXT("ImportFailed"), TEXT("Reimport failed"));
	}
	const bool bSave = FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true);
	if (!FUnrealMCPUtils::CheckoutAndSave(Asset, bSave, Error, &Code))
	{
		return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("SaveFailed") : Code, Error);
	}
	CheckoutGuard.Commit();

	const bool bDirty = Asset->GetOutermost() && Asset->GetOutermost()->IsDirty();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("class"), Asset->GetClass()->GetName());
	Payload->SetStringField(TEXT("source_file"), Preferred);
	Payload->SetBoolField(TEXT("reimported"), true);
	Payload->SetBoolField(TEXT("save_requested"), bSave);
	Payload->SetBoolField(TEXT("saved"), bSave && !bDirty);
	Payload->SetBoolField(TEXT("dirty"), bDirty);
	return FUnrealMCPResult::Ok(Payload);
}
