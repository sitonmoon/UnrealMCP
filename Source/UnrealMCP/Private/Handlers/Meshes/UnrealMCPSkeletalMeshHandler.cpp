#include "Handlers/Meshes/UnrealMCPSkeletalMeshHandler.h"

#include "Animation/AnimInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Utils/UnrealMCPUtils.h"

namespace _SkeletalMeshHandler
{
	int32 CountTriangles(const USkeletalMesh* Mesh, int32 LodIndex)
	{
		const FSkeletalMeshRenderData* RenderData = Mesh ? Mesh->GetResourceForRendering() : nullptr;
		if (!RenderData || !RenderData->LODRenderData.IsValidIndex(LodIndex))
		{
			return 0;
		}

		int32 Count = 0;
		for (const FSkelMeshRenderSection& Section : RenderData->LODRenderData[LodIndex].RenderSections)
		{
			Count += static_cast<int32>(Section.NumTriangles);
		}
		return Count;
	}

	int32 CountVertices(const USkeletalMesh* Mesh, int32 LodIndex)
	{
		const FSkeletalMeshRenderData* RenderData = Mesh ? Mesh->GetResourceForRendering() : nullptr;
		if (!RenderData || !RenderData->LODRenderData.IsValidIndex(LodIndex))
		{
			return 0;
		}
		return static_cast<int32>(RenderData->LODRenderData[LodIndex].GetNumVertices());
	}

	int32 CountSections(const USkeletalMesh* Mesh, int32 LodIndex)
	{
		const FSkeletalMeshRenderData* RenderData = Mesh ? Mesh->GetResourceForRendering() : nullptr;
		if (!RenderData || !RenderData->LODRenderData.IsValidIndex(LodIndex))
		{
			return 0;
		}
		return RenderData->LODRenderData[LodIndex].RenderSections.Num();
	}

	bool RejectWildcard(const FString& Path, FString& OutError)
	{
		if (Path.Contains(TEXT("*")))
		{
			OutError = TEXT("Exact asset path is required");
			return false;
		}
		return true;
	}

	TArray<FName> MaterialSlotNames(const USkeletalMesh* Mesh)
	{
		TArray<FName> SlotNames;
		if (!Mesh)
		{
			return SlotNames;
		}
		const TArray<FSkeletalMaterial>& Materials = Mesh->GetMaterials();
		SlotNames.Reserve(Materials.Num());
		for (const FSkeletalMaterial& Material : Materials)
		{
			SlotNames.Add(Material.MaterialSlotName);
		}
		return SlotNames;
	}

	bool ResolveMaterialSlot(
		const USkeletalMesh* Mesh,
		const TSharedPtr<FJsonObject>& Params,
		int32& OutIndex,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr)
	{
		return FUnrealMCPUtils::ResolveMaterialSlot(
			MaterialSlotNames(Mesh), Params, OutIndex, OutCode, OutError, OutDetails);
	}

	TSharedPtr<FJsonObject> SocketToJson(const USkeletalMeshSocket* Socket, int32 Index)
	{
		TSharedPtr<FJsonObject> Json = FUnrealMCPUtils::NamedTransformToJson(
			Socket->SocketName.ToString(),
			Socket->RelativeLocation,
			Socket->RelativeRotation,
			Socket->RelativeScale,
			Index);
		Json->SetStringField(TEXT("bone"), FUnrealMCPUtils::SlotNameString(Socket->BoneName));
		Json->SetBoolField(TEXT("force_always_animated"), Socket->bForceAlwaysAnimated);
		return Json;
	}

	USkeletalMeshSocket* FindMeshSocket(USkeletalMesh* Mesh, const FString& Name, int32& OutIndex)
	{
		OutIndex = INDEX_NONE;
		if (!Mesh || Name.IsEmpty())
		{
			return nullptr;
		}

		const FName SocketName(*Name);
		TArray<USkeletalMeshSocket*>& Sockets = Mesh->GetMeshOnlySocketList();
		for (int32 Index = 0; Index < Sockets.Num(); ++Index)
		{
			USkeletalMeshSocket* Socket = Sockets[Index];
			if (Socket && Socket->SocketName == SocketName)
			{
				OutIndex = Index;
				return Socket;
			}
		}
		return nullptr;
	}

	bool BoneExists(const USkeletalMesh* Mesh, const FString& BoneName)
	{
		return Mesh && !BoneName.IsEmpty() && Mesh->GetRefSkeleton().FindBoneIndex(*BoneName) != INDEX_NONE;
	}

	TArray<FString> SocketNames(const USkeletalMesh* Mesh)
	{
		TArray<FString> Names;
		if (!Mesh)
		{
			return Names;
		}
		for (const USkeletalMeshSocket* Socket : Mesh->GetMeshOnlySocketList())
		{
			if (Socket)
			{
				Names.Add(Socket->SocketName.ToString());
			}
		}
		return Names;
	}

	FString BoneNotFoundMessage(const USkeletalMesh* Mesh, const FString& BoneName)
	{
		TArray<FString> Names;
		if (Mesh)
		{
			const FReferenceSkeleton& RefSkeleton = Mesh->GetRefSkeleton();
			Names.Reserve(RefSkeleton.GetNum());
			for (int32 Index = 0; Index < RefSkeleton.GetNum(); ++Index)
			{
				Names.Add(RefSkeleton.GetBoneName(Index).ToString());
			}
		}
		return FString::Printf(TEXT("Bone '%s' was not found"), *BoneName)
			+ FUnrealMCPUtils::SuggestNames(Names, BoneName);
	}

	FString SocketNotFoundMessage(const USkeletalMesh* Mesh, const FString& Name)
	{
		return FString::Printf(TEXT("Socket '%s' was not found"), *Name)
			+ FUnrealMCPUtils::SuggestNames(SocketNames(Mesh), Name);
	}

	FUnrealMCPResult SocketFieldError(const FString& Code, const FString& Error)
	{
		return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("InvalidRequest") : Code, Error);
	}

	TSharedPtr<FJsonObject> LodToJson(const USkeletalMesh* Mesh, int32 LodIndex)
	{
		float ScreenSize = 0.f;
		if (const FSkeletalMeshLODInfo* Info = Mesh->GetLODInfo(LodIndex))
		{
			ScreenSize = Info->ScreenSize.Default;
		}

		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), LodIndex);
		Json->SetNumberField(TEXT("vertices"), CountVertices(Mesh, LodIndex));
		Json->SetNumberField(TEXT("triangles"), CountTriangles(Mesh, LodIndex));
		Json->SetNumberField(TEXT("sections"), CountSections(Mesh, LodIndex));
		Json->SetNumberField(TEXT("screen_size"), ScreenSize);
		return Json;
	}

	TSharedPtr<FJsonObject> SettingsToJson(const USkeletalMesh* Mesh)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("path"), Mesh->GetPathName());
		Json->SetStringField(TEXT("physics_asset"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh->GetPhysicsAsset()));
		Json->SetStringField(TEXT("shadow_physics_asset"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh->GetShadowPhysicsAsset()));
		Json->SetStringField(TEXT("post_process_anim_blueprint"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh->GetPostProcessAnimBlueprint()));
		Json->SetBoolField(TEXT("enable_per_poly_collision"), Mesh->GetEnablePerPolyCollision());
		return Json;
	}

	bool LoadPhysicsAssetParam(const FString& Path, UPhysicsAsset*& OutAsset, FString& OutError)
	{
		OutAsset = nullptr;
		if (Path.IsEmpty())
		{
			return true;
		}
		if (!RejectWildcard(Path, OutError))
		{
			return false;
		}

		FString LoadError;
		OutAsset = FUnrealMCPUtils::LoadAssetOfClass<UPhysicsAsset>(Path, LoadError);
		if (!OutAsset)
		{
			OutError = LoadError.IsEmpty() ? FString::Printf(TEXT("Physics asset '%s' was not found"), *Path) : LoadError;
			return false;
		}
		return true;
	}

	bool LoadAnimClassParam(const FString& Path, UClass*& OutClass, FString& OutError)
	{
		OutClass = nullptr;
		if (Path.IsEmpty())
		{
			return true;
		}
		if (!RejectWildcard(Path, OutError))
		{
			return false;
		}

		UClass* Class = FUnrealMCPUtils::ResolveClass(Path, OutError);
		if (!Class || !Class->IsChildOf(UAnimInstance::StaticClass()))
		{
			if (OutError.IsEmpty())
			{
				OutError = FString::Printf(TEXT("Anim instance class '%s' was not found"), *Path);
			}
			return false;
		}
		OutClass = Class;
		return true;
	}
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("list_lods")) return HandleListLods(Params);
	if (Method == TEXT("set_material")) return HandleSetMaterial(Params);
	if (Method == TEXT("list_sockets")) return HandleListSockets(Params);
	if (Method == TEXT("add_socket")) return HandleAddSocket(Params);
	if (Method == TEXT("remove_socket")) return HandleRemoveSocket(Params);
	if (Method == TEXT("set_socket")) return HandleSetSocket(Params);
	if (Method == TEXT("set_settings")) return HandleSetSettings(Params);
	if (Method == TEXT("capture")) return HandleCapture(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	TSharedPtr<FJsonObject> BoundsJson = MakeShared<FJsonObject>();
	BoundsJson->SetObjectField(TEXT("origin"), FUnrealMCPUtils::VectorToJson(Bounds.Origin));
	BoundsJson->SetObjectField(TEXT("box_extent"), FUnrealMCPUtils::VectorToJson(Bounds.BoxExtent));
	BoundsJson->SetNumberField(TEXT("sphere_radius"), Bounds.SphereRadius);

	TArray<TSharedPtr<FJsonValue>> MorphTargets;
	for (const FString& MorphName : Mesh->K2_GetAllMorphTargetNames())
	{
		MorphTargets.Add(MakeShared<FJsonValueString>(MorphName));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetStringField(TEXT("name"), Mesh->GetName());
	Payload->SetObjectField(TEXT("bounds"), BoundsJson);
	Payload->SetNumberField(TEXT("lod_count"), Mesh->GetLODNum());
	Payload->SetNumberField(TEXT("vertex_count"), _SkeletalMeshHandler::CountVertices(Mesh, 0));
	Payload->SetNumberField(TEXT("triangle_count"), _SkeletalMeshHandler::CountTriangles(Mesh, 0));
	Payload->SetNumberField(TEXT("bone_count"), Mesh->GetRefSkeleton().GetNum());
	Payload->SetArrayField(TEXT("materials"), FUnrealMCPUtils::MaterialSlotsToJson(Mesh->GetMaterials()));
	Payload->SetNumberField(TEXT("socket_count"), Mesh->GetMeshOnlySocketList().Num());
	Payload->SetArrayField(TEXT("morph_targets"), MorphTargets);
	Payload->SetStringField(TEXT("skeleton"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh->GetSkeleton()));
	Payload->SetStringField(TEXT("physics_asset"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh->GetPhysicsAsset()));
	Payload->SetStringField(TEXT("shadow_physics_asset"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh->GetShadowPhysicsAsset()));
	Payload->SetStringField(TEXT("post_process_anim_blueprint"), FUnrealMCPUtils::AssetPathOrEmpty(Mesh->GetPostProcessAnimBlueprint()));
	Payload->SetBoolField(TEXT("enable_per_poly_collision"), Mesh->GetEnablePerPolyCollision());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::HandleListLods(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const int32 LodCount = Mesh->GetLODNum();
	TArray<TSharedPtr<FJsonValue>> Lods;
	for (int32 LodIndex = 0; LodIndex < LodCount; ++LodIndex)
	{
		Lods.Add(MakeShared<FJsonValueObject>(_SkeletalMeshHandler::LodToJson(Mesh, LodIndex)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetArrayField(TEXT("lods"), Lods);
	Payload->SetNumberField(TEXT("total"), LodCount);
	Payload->SetNumberField(TEXT("count"), LodCount);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::HandleSetMaterial(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Params->HasField(TEXT("material")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("material is required"));
	}

	int32 Index = INDEX_NONE;
	TSharedPtr<FJsonObject> SlotDetails;
	if (!_SkeletalMeshHandler::ResolveMaterialSlot(Mesh, Params, Index, Code, Error, &SlotDetails))
	{
		return FUnrealMCPResult::Error(Code, Error, SlotDetails);
	}

	const FString MaterialPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("material"));
	UMaterialInterface* Material = nullptr;
	if (!MaterialPath.IsEmpty())
	{
		if (!_SkeletalMeshHandler::RejectWildcard(MaterialPath, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		FString LoadError;
		UObject* Object = FUnrealMCPUtils::LoadAsset(MaterialPath, LoadError);
		Material = Cast<UMaterialInterface>(Object);
		if (!Material)
		{
			const FString Message = LoadError.IsEmpty()
				? FString::Printf(TEXT("Material '%s' was not found"), *MaterialPath)
				: LoadError;
			if (LoadError.IsEmpty())
			{
				FString FindError;
				TArray<FString> Suggestions;
				FUnrealMCPUtils::FindAssetData(MaterialPath, FindError, Suggestions);
				return FUnrealMCPResult::Error(
					TEXT("MaterialNotFound"),
					Message,
					FUnrealMCPUtils::NotFoundDetails(
						TEXT("material"), MaterialPath, Suggestions));
			}
			return FUnrealMCPResult::Error(TEXT("MaterialNotFound"), Message);
		}
	}

	if (Mesh->GetMaterials()[Index].MaterialInterface == Material)
	{
		TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::MaterialSlotToJson(
			Index,
			Mesh->GetMaterials()[Index].MaterialSlotName,
			Mesh->GetMaterials()[Index].MaterialInterface);
		Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	TArray<FSkeletalMaterial> Materials = Mesh->GetMaterials();
	Materials[Index].MaterialInterface = Material;
	Mesh->PreEditChange(nullptr);
	Mesh->SetMaterials(Materials);
	Mesh->PostEditChange();

	TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::MaterialSlotToJson(
		Index,
		Mesh->GetMaterials()[Index].MaterialSlotName,
		Mesh->GetMaterials()[Index].MaterialInterface);
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::HandleListSockets(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	struct FSocketRow
	{
		const USkeletalMeshSocket* Socket = nullptr;
		int32 SourceIndex = 0;
	};
	TArray<FSocketRow> Rows;
	const TArray<USkeletalMeshSocket*>& MeshSockets = Mesh->GetMeshOnlySocketList();
	for (int32 Index = 0; Index < MeshSockets.Num(); ++Index)
	{
		if (MeshSockets[Index])
		{
			Rows.Add({MeshSockets[Index], Index});
		}
	}
	Rows.Sort([](const FSocketRow& A, const FSocketRow& B)
	{
		return A.Socket->SocketName.ToString() < B.Socket->SocketName.ToString();
	});
	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 500, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const int32 End = FMath::Min(Rows.Num(), Offset + Limit);

	TArray<TSharedPtr<FJsonValue>> Sockets;
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Sockets.Add(MakeShared<FJsonValueObject>(
			_SkeletalMeshHandler::SocketToJson(Rows[Index].Socket, Rows[Index].SourceIndex)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetArrayField(TEXT("sockets"), Sockets);
	Payload->SetNumberField(TEXT("total"), Rows.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Sockets.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Rows.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::HandleAddSocket(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty() || Name == TEXT("None"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	if (Mesh->FindSocket(*Name))
	{
		return FUnrealMCPResult::Error(TEXT("SocketExists"), FString::Printf(TEXT("Socket '%s' already exists"), *Name));
	}

	if (!Params->HasField(TEXT("bone")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("bone is required"));
	}
	const FString BoneName = FUnrealMCPUtils::GetStringParam(Params, TEXT("bone"));
	if (!_SkeletalMeshHandler::BoneExists(Mesh, BoneName))
	{
		return FUnrealMCPResult::Error(TEXT("BoneNotFound"), _SkeletalMeshHandler::BoneNotFoundMessage(Mesh, BoneName));
	}

	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	FVector Scale = FVector::OneVector;
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, Error)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, Error)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("scale"), Scale, bScale, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	bool bForce = false;
	bool bForceAlwaysAnimated = false;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("force_always_animated"), bForce, bForceAlwaysAnimated, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	USkeletalMeshSocket* Socket = NewObject<USkeletalMeshSocket>(Mesh, NAME_None, RF_Transactional);
	Socket->SocketName = *Name;
	Socket->RelativeScale = FVector::OneVector;
	FString SocketCode;
	if (!FUnrealMCPUtils::ApplySkeletalSocketFields(Socket, Mesh->GetSkeleton(), &Mesh->GetRefSkeleton(), Params, true, Error, &SocketCode))
	{
		FUnrealMCPUtils::ReleaseToTransient(Socket);
		return _SkeletalMeshHandler::SocketFieldError(SocketCode, Error);
	}
	Socket->bForceAlwaysAnimated = bForceAlwaysAnimated;
	Mesh->GetMeshOnlySocketList().Add(Socket);

	int32 Index = INDEX_NONE;
	_SkeletalMeshHandler::FindMeshSocket(Mesh, Name, Index);
	TSharedPtr<FJsonObject> Payload = _SkeletalMeshHandler::SocketToJson(Socket, Index);
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::HandleRemoveSocket(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	int32 Index = INDEX_NONE;
	USkeletalMeshSocket* Socket = _SkeletalMeshHandler::FindMeshSocket(Mesh, Name, Index);
	if (!Socket)
	{
		return FUnrealMCPResult::Error(TEXT("SocketNotFound"), _SkeletalMeshHandler::SocketNotFoundMessage(Mesh, Name));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Mesh->GetMeshOnlySocketList().Remove(Socket);
	FUnrealMCPUtils::ReleaseToTransient(Socket);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::HandleSetSocket(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}

	int32 Index = INDEX_NONE;
	USkeletalMeshSocket* Socket = _SkeletalMeshHandler::FindMeshSocket(Mesh, Name, Index);
	if (!Socket)
	{
		return FUnrealMCPResult::Error(TEXT("SocketNotFound"), _SkeletalMeshHandler::SocketNotFoundMessage(Mesh, Name));
	}

	FVector Location = Socket->RelativeLocation;
	FRotator Rotation = Socket->RelativeRotation;
	FVector Scale = Socket->RelativeScale;
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	if (!FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, Error)
		|| !FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, Error)
		|| !FUnrealMCPUtils::ReadPartialVector(Params, TEXT("scale"), Scale, bScale, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	const bool bBone = Params->HasField(TEXT("bone"));
	const FString BoneName = FUnrealMCPUtils::GetStringParam(Params, TEXT("bone"));
	if (bBone && !_SkeletalMeshHandler::BoneExists(Mesh, BoneName))
	{
		return FUnrealMCPResult::Error(TEXT("BoneNotFound"), _SkeletalMeshHandler::BoneNotFoundMessage(Mesh, BoneName));
	}

	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	const bool bRename = !NewName.IsEmpty() && NewName != Name;
	if (bRename)
	{
		if (NewName == TEXT("None"))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is invalid"));
		}
		if (USkeletalMeshSocket* Existing = Mesh->FindSocket(*NewName))
		{
			if (Existing != Socket)
			{
				return FUnrealMCPResult::Error(TEXT("SocketExists"), FString::Printf(TEXT("Socket '%s' already exists"), *NewName));
			}
		}
	}

	bool bForce = false;
	bool bForceAlwaysAnimated = Socket->bForceAlwaysAnimated;
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("force_always_animated"), bForce, bForceAlwaysAnimated, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!bLocation && !bRotation && !bScale && !bBone && !bRename && !bForce)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one socket field is required"));
	}
	if (Mesh->GetSkeleton() && Socket->BoneName.IsNone() && !bBone)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("bone is required"));
	}

	const bool bUnchanged = !bRename
		&& (!bBone || BoneName == Socket->BoneName.ToString())
		&& (!bForce || bForceAlwaysAnimated == Socket->bForceAlwaysAnimated)
		&& (!bLocation || Location.Equals(Socket->RelativeLocation))
		&& (!bRotation || Rotation.Equals(Socket->RelativeRotation))
		&& (!bScale || Scale.Equals(Socket->RelativeScale));
	if (bUnchanged)
	{
		TSharedPtr<FJsonObject> Payload = _SkeletalMeshHandler::SocketToJson(Socket, Index);
		Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(Socket);
	FString SocketCode;
	if (!FUnrealMCPUtils::ApplySkeletalSocketFields(Socket, Mesh->GetSkeleton(), &Mesh->GetRefSkeleton(), Params, false, Error, &SocketCode))
	{
		return _SkeletalMeshHandler::SocketFieldError(SocketCode, Error);
	}
	if (bRename)
	{
		Socket->SocketName = *NewName;
	}
	if (bForce)
	{
		Socket->bForceAlwaysAnimated = bForceAlwaysAnimated;
	}

	_SkeletalMeshHandler::FindMeshSocket(Mesh, Socket->SocketName.ToString(), Index);
	TSharedPtr<FJsonObject> Payload = _SkeletalMeshHandler::SocketToJson(Socket, Index);
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, Payload);
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bPhysics = Params->HasField(TEXT("physics_asset"));
	const bool bShadowPhysics = Params->HasField(TEXT("shadow_physics_asset"));
	const bool bPostProcess = Params->HasField(TEXT("post_process_anim_blueprint"));
	bool bPerPoly = false;
	bool bEnablePerPolyCollision = Mesh->GetEnablePerPolyCollision();
	if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("enable_per_poly_collision"), bPerPoly, bEnablePerPolyCollision, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!bPhysics && !bShadowPhysics && !bPostProcess && !bPerPoly)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one setting is required"));
	}

	UPhysicsAsset* PhysicsAsset = Mesh->GetPhysicsAsset();
	if (bPhysics && !_SkeletalMeshHandler::LoadPhysicsAssetParam(FUnrealMCPUtils::GetStringParam(Params, TEXT("physics_asset")), PhysicsAsset, Error))
	{
		return FUnrealMCPResult::Error(Error.Contains(TEXT("Exact asset path")) ? TEXT("InvalidRequest") : TEXT("PhysicsAssetNotFound"), Error);
	}

	UPhysicsAsset* ShadowPhysicsAsset = Mesh->GetShadowPhysicsAsset();
	if (bShadowPhysics && !_SkeletalMeshHandler::LoadPhysicsAssetParam(FUnrealMCPUtils::GetStringParam(Params, TEXT("shadow_physics_asset")), ShadowPhysicsAsset, Error))
	{
		return FUnrealMCPResult::Error(Error.Contains(TEXT("Exact asset path")) ? TEXT("InvalidRequest") : TEXT("PhysicsAssetNotFound"), Error);
	}

	UClass* PostProcessClass = Mesh->GetPostProcessAnimBlueprint();
	if (bPostProcess && !_SkeletalMeshHandler::LoadAnimClassParam(FUnrealMCPUtils::GetStringParam(Params, TEXT("post_process_anim_blueprint")), PostProcessClass, Error))
	{
		return FUnrealMCPResult::Error(Error.Contains(TEXT("Exact asset path")) ? TEXT("InvalidRequest") : TEXT("AnimClassNotFound"), Error);
	}

	const bool bPhysicsChanged = bPhysics && PhysicsAsset != Mesh->GetPhysicsAsset();
	const bool bShadowChanged = bShadowPhysics && ShadowPhysicsAsset != Mesh->GetShadowPhysicsAsset();
	const bool bPostProcessChanged = bPostProcess && PostProcessClass != Mesh->GetPostProcessAnimBlueprint();
	const bool bPerPolyChanged = bPerPoly && bEnablePerPolyCollision != Mesh->GetEnablePerPolyCollision();
	if (!bPhysicsChanged && !bShadowChanged && !bPostProcessChanged && !bPerPolyChanged)
	{
		return FUnrealMCPResult::Ok(_SkeletalMeshHandler::SettingsToJson(Mesh));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (bPhysicsChanged)
	{
		Mesh->SetPhysicsAsset(PhysicsAsset);
	}
	if (bShadowChanged)
	{
		Mesh->SetShadowPhysicsAsset(ShadowPhysicsAsset);
	}
	if (bPostProcessChanged)
	{
		Mesh->SetPostProcessAnimBlueprint(PostProcessClass);
	}
	if (bPerPolyChanged)
	{
		Mesh->SetEnablePerPolyCollision(bEnablePerPolyCollision);
		Mesh->BuildPhysicsData();
	}
	if (bPhysicsChanged)
	{
		RefreshSkelMeshOnPhysicsAssetChange(Mesh);
	}

	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, _SkeletalMeshHandler::SettingsToJson(Mesh));
}

FUnrealMCPResult FUnrealMCPSkeletalMeshHandler::HandleCapture(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	USkeletalMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<USkeletalMesh>(Params, TEXT("NotSkeletalMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	int32 MaxEdge = 1024;
	if (!FUnrealMCPUtils::ReadCaptureMaxEdge(Params, MaxEdge, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	UAnimationAsset* Animation = nullptr;
	const FString AnimationPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
	if (!AnimationPath.IsEmpty())
	{
		Animation = FUnrealMCPUtils::LoadAssetOfClass<UAnimationAsset>(AnimationPath, Error);
		if (!Animation)
		{
			return FUnrealMCPResult::Error(TEXT("NotAnimation"), Error);
		}
	}

	const float Time = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("time"), 0.0));
	const float Yaw = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("yaw"), 225.0));
	const float Pitch = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("pitch"), -20.0));
	const float DistanceScale = static_cast<float>(FUnrealMCPUtils::GetNumberParam(Params, TEXT("distance_scale"), 1.15));

	FUnrealMCPResult Result = FUnrealMCPUtils::CaptureSkeletalPreview(Mesh, Animation, Time, Yaw, Pitch, DistanceScale, MaxEdge);
	if (Result.bOk && Result.Payload.IsValid())
	{
		Result.Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	}
	return Result;
}
