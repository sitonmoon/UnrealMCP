#include "Handlers/Meshes/UnrealMCPStaticMeshHandler.h"

#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshSocket.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshResources.h"
#include "Utils/UnrealMCPUtils.h"

namespace _StaticMeshHandler
{
	FString SocketNotFoundMessage(const UStaticMesh* Mesh, const FString& Name)
	{
		TArray<FString> Names;
		if (Mesh)
		{
			Names.Reserve(Mesh->Sockets.Num());
			for (const UStaticMeshSocket* Socket : Mesh->Sockets)
			{
				if (Socket)
				{
					Names.Add(Socket->SocketName.ToString());
				}
			}
		}
		return FString::Printf(TEXT("Socket '%s' was not found"), *Name)
			+ FUnrealMCPUtils::SuggestNames(Names, Name);
	}

	int32 CountLods(const UStaticMesh* Mesh)
	{
		return Mesh ? FMath::Max(Mesh->GetNumLODs(), Mesh->GetNumSourceModels()) : 0;
	}

	int32 CountTriangles(const UStaticMesh* Mesh, int32 LodIndex)
	{
		const FStaticMeshRenderData* RenderData = Mesh ? Mesh->GetRenderData() : nullptr;
		if (!RenderData || !RenderData->LODResources.IsValidIndex(LodIndex))
		{
			return 0;
		}
		return RenderData->LODResources[LodIndex].GetNumTriangles();
	}

	int32 CountTexCoords(const UStaticMesh* Mesh, int32 LodIndex)
	{
		const FStaticMeshRenderData* RenderData = Mesh ? Mesh->GetRenderData() : nullptr;
		if (!RenderData || !RenderData->LODResources.IsValidIndex(LodIndex))
		{
			return 0;
		}
		return RenderData->LODResources[LodIndex].GetNumTexCoords();
	}

	FString CollisionFlagToString(ECollisionTraceFlag Flag)
	{
		switch (Flag)
		{
		case CTF_UseDefault:
			return TEXT("project_default");
		case CTF_UseSimpleAndComplex:
			return TEXT("simple_and_complex");
		case CTF_UseSimpleAsComplex:
			return TEXT("simple_as_complex");
		case CTF_UseComplexAsSimple:
			return TEXT("complex_as_simple");
		default:
			return FString();
		}
	}

	bool CollisionFlagFromString(const FString& Text, ECollisionTraceFlag& OutFlag)
	{
		if (Text == TEXT("project_default"))
		{
			OutFlag = CTF_UseDefault;
			return true;
		}
		if (Text == TEXT("simple_and_complex"))
		{
			OutFlag = CTF_UseSimpleAndComplex;
			return true;
		}
		if (Text == TEXT("simple_as_complex"))
		{
			OutFlag = CTF_UseSimpleAsComplex;
			return true;
		}
		if (Text == TEXT("complex_as_simple"))
		{
			OutFlag = CTF_UseComplexAsSimple;
			return true;
		}
		return false;
	}

	TArray<FName> MaterialSlotNames(const UStaticMesh* Mesh)
	{
		TArray<FName> SlotNames;
		if (!Mesh)
		{
			return SlotNames;
		}
		const TArray<FStaticMaterial>& Materials = Mesh->GetStaticMaterials();
		SlotNames.Reserve(Materials.Num());
		for (const FStaticMaterial& Material : Materials)
		{
			SlotNames.Add(Material.MaterialSlotName);
		}
		return SlotNames;
	}

	TSharedPtr<FJsonObject> SocketToJson(const UStaticMeshSocket* Socket, int32 Index)
	{
		TSharedPtr<FJsonObject> Json = FUnrealMCPUtils::NamedTransformToJson(
			Socket->SocketName.ToString(),
			Socket->RelativeLocation,
			Socket->RelativeRotation,
			Socket->RelativeScale,
			Index);
		Json->SetStringField(TEXT("tag"), Socket->Tag);
		return Json;
	}

	int32 FindSocketIndex(const UStaticMesh* Mesh, const UStaticMeshSocket* Socket)
	{
		if (!Mesh || !Socket)
		{
			return INDEX_NONE;
		}
		return Mesh->Sockets.IndexOfByKey(Socket);
	}

	bool ResolveMaterialSlot(
		const UStaticMesh* Mesh,
		const TSharedPtr<FJsonObject>& Params,
		int32& OutIndex,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr)
	{
		return FUnrealMCPUtils::ResolveMaterialSlot(
			MaterialSlotNames(Mesh), Params, OutIndex, OutCode, OutError, OutDetails);
	}

	bool ReadSocketTransform(
		const TSharedPtr<FJsonObject>& Params,
		FVector& Location,
		FRotator& Rotation,
		FVector& Scale,
		bool& bLocation,
		bool& bRotation,
		bool& bScale,
		FString& OutError)
	{
		return FUnrealMCPUtils::ReadPartialVector(Params, TEXT("location"), Location, bLocation, OutError)
			&& FUnrealMCPUtils::ReadPartialRotator(Params, TEXT("rotation"), Rotation, bRotation, OutError)
			&& FUnrealMCPUtils::ReadPartialVector(Params, TEXT("scale"), Scale, bScale, OutError);
	}

	TSharedPtr<FJsonObject> LodToJson(const UStaticMesh* Mesh, int32 LodIndex)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), LodIndex);
		Json->SetNumberField(TEXT("vertices"), Mesh->GetNumVertices(LodIndex));
		Json->SetNumberField(TEXT("triangles"), CountTriangles(Mesh, LodIndex));
		Json->SetNumberField(TEXT("sections"), Mesh->GetNumSections(LodIndex));
		float ScreenSize = 0.f;
		if (LodIndex >= 0 && LodIndex < Mesh->GetNumSourceModels())
		{
			ScreenSize = Mesh->GetSourceModel(LodIndex).ScreenSize.Default;
		}
		Json->SetNumberField(TEXT("screen_size"), ScreenSize);
		return Json;
	}
}

FUnrealMCPResult FUnrealMCPStaticMeshHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("list_lods")) return HandleListLods(Params);
	if (Method == TEXT("set_material")) return HandleSetMaterial(Params);
	if (Method == TEXT("list_sockets")) return HandleListSockets(Params);
	if (Method == TEXT("add_socket")) return HandleAddSocket(Params);
	if (Method == TEXT("remove_socket")) return HandleRemoveSocket(Params);
	if (Method == TEXT("set_socket")) return HandleSetSocket(Params);
	if (Method == TEXT("set_settings")) return HandleSetSettings(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPStaticMeshHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStaticMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<UStaticMesh>(Params, TEXT("NotStaticMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FBoxSphereBounds Bounds = Mesh->GetBounds();
	TSharedPtr<FJsonObject> BoundsJson = MakeShared<FJsonObject>();
	BoundsJson->SetObjectField(TEXT("origin"), FUnrealMCPUtils::VectorToJson(Bounds.Origin));
	BoundsJson->SetObjectField(TEXT("box_extent"), FUnrealMCPUtils::VectorToJson(Bounds.BoxExtent));
	BoundsJson->SetNumberField(TEXT("sphere_radius"), Bounds.SphereRadius);

	const UBodySetup* BodySetup = Mesh->GetBodySetup();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetStringField(TEXT("name"), Mesh->GetName());
	Payload->SetObjectField(TEXT("bounds"), BoundsJson);
	Payload->SetNumberField(TEXT("lod_count"), _StaticMeshHandler::CountLods(Mesh));
	Payload->SetStringField(TEXT("lod_group"), FUnrealMCPUtils::SlotNameString(Mesh->LODGroup));
	Payload->SetNumberField(TEXT("vertex_count"), Mesh->GetNumVertices(0));
	Payload->SetNumberField(TEXT("triangle_count"), _StaticMeshHandler::CountTriangles(Mesh, 0));
	Payload->SetArrayField(TEXT("materials"), FUnrealMCPUtils::MaterialSlotsToJson(Mesh->GetStaticMaterials()));
	Payload->SetNumberField(TEXT("material_count"), Mesh->GetStaticMaterials().Num());
	Payload->SetNumberField(TEXT("socket_count"), Mesh->Sockets.Num());
	Payload->SetNumberField(TEXT("lightmap_resolution"), Mesh->GetLightMapResolution());
	Payload->SetNumberField(TEXT("lightmap_coordinate_index"), Mesh->GetLightMapCoordinateIndex());
	Payload->SetNumberField(TEXT("lod_for_collision"), Mesh->LODForCollision);
	Payload->SetStringField(TEXT("collision_complexity"), BodySetup ? _StaticMeshHandler::CollisionFlagToString(BodySetup->CollisionTraceFlag) : FString());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPStaticMeshHandler::HandleListLods(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStaticMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<UStaticMesh>(Params, TEXT("NotStaticMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const int32 LodCount = _StaticMeshHandler::CountLods(Mesh);
	TArray<TSharedPtr<FJsonValue>> Lods;
	for (int32 LodIndex = 0; LodIndex < LodCount; ++LodIndex)
	{
		Lods.Add(MakeShared<FJsonValueObject>(_StaticMeshHandler::LodToJson(Mesh, LodIndex)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetArrayField(TEXT("lods"), Lods);
	Payload->SetNumberField(TEXT("total"), LodCount);
	Payload->SetNumberField(TEXT("count"), LodCount);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPStaticMeshHandler::HandleSetMaterial(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStaticMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<UStaticMesh>(Params, TEXT("NotStaticMesh"), Code, Error);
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
	if (!_StaticMeshHandler::ResolveMaterialSlot(Mesh, Params, Index, Code, Error, &SlotDetails))
	{
		return FUnrealMCPResult::Error(Code, Error, SlotDetails);
	}

	const FString MaterialPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("material"));
	UMaterialInterface* Material = nullptr;
	if (!MaterialPath.IsEmpty())
	{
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

	const FStaticMaterial& Slot = Mesh->GetStaticMaterials()[Index];
	if (Slot.MaterialInterface == Material)
	{
		TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::MaterialSlotToJson(
			Index,
			Mesh->GetStaticMaterials()[Index].MaterialSlotName,
			Mesh->GetStaticMaterials()[Index].MaterialInterface);
		Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Mesh->SetMaterial(Index, Material);
	TSharedPtr<FJsonObject> Payload = FUnrealMCPUtils::MaterialSlotToJson(
		Index,
		Mesh->GetStaticMaterials()[Index].MaterialSlotName,
		Mesh->GetStaticMaterials()[Index].MaterialInterface);
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, Payload);
}

FUnrealMCPResult FUnrealMCPStaticMeshHandler::HandleListSockets(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStaticMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<UStaticMesh>(Params, TEXT("NotStaticMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	struct FSocketRow
	{
		const UStaticMeshSocket* Socket = nullptr;
		int32 SourceIndex = 0;
	};
	TArray<FSocketRow> Rows;
	for (int32 Index = 0; Index < Mesh->Sockets.Num(); ++Index)
	{
		if (Mesh->Sockets[Index])
		{
			Rows.Add({Mesh->Sockets[Index], Index});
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
			_StaticMeshHandler::SocketToJson(Rows[Index].Socket, Rows[Index].SourceIndex)));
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

FUnrealMCPResult FUnrealMCPStaticMeshHandler::HandleAddSocket(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStaticMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<UStaticMesh>(Params, TEXT("NotStaticMesh"), Code, Error);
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

	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	FVector Scale = FVector::OneVector;
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	if (!_StaticMeshHandler::ReadSocketTransform(Params, Location, Rotation, Scale, bLocation, bRotation, bScale, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	UStaticMeshSocket* Socket = NewObject<UStaticMeshSocket>(Mesh, NAME_None, RF_Transactional);
	Socket->SocketName = *Name;
	Socket->RelativeLocation = Location;
	Socket->RelativeRotation = Rotation;
	Socket->RelativeScale = Scale;
	Socket->Tag = FUnrealMCPUtils::GetStringParam(Params, TEXT("tag"));
	Mesh->AddSocket(Socket);

	TSharedPtr<FJsonObject> Payload = _StaticMeshHandler::SocketToJson(Socket, _StaticMeshHandler::FindSocketIndex(Mesh, Socket));
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, Payload);
}

FUnrealMCPResult FUnrealMCPStaticMeshHandler::HandleRemoveSocket(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStaticMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<UStaticMesh>(Params, TEXT("NotStaticMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	UStaticMeshSocket* Socket = Mesh->FindSocket(*Name);
	if (!Socket)
	{
		return FUnrealMCPResult::Error(TEXT("SocketNotFound"), _StaticMeshHandler::SocketNotFoundMessage(Mesh, Name));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	Mesh->RemoveSocket(Socket);
	FUnrealMCPUtils::ReleaseToTransient(Socket);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetBoolField(TEXT("removed"), true);
	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, Payload);
}

FUnrealMCPResult FUnrealMCPStaticMeshHandler::HandleSetSocket(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStaticMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<UStaticMesh>(Params, TEXT("NotStaticMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	if (Name.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name is required"));
	}
	UStaticMeshSocket* Socket = Mesh->FindSocket(*Name);
	if (!Socket)
	{
		return FUnrealMCPResult::Error(TEXT("SocketNotFound"), _StaticMeshHandler::SocketNotFoundMessage(Mesh, Name));
	}

	FVector Location = Socket->RelativeLocation;
	FRotator Rotation = Socket->RelativeRotation;
	FVector Scale = Socket->RelativeScale;
	bool bLocation = false;
	bool bRotation = false;
	bool bScale = false;
	if (!_StaticMeshHandler::ReadSocketTransform(Params, Location, Rotation, Scale, bLocation, bRotation, bScale, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	const FString NewName = FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name"));
	const bool bRename = !NewName.IsEmpty() && NewName != Name;
	if (bRename)
	{
		if (NewName == TEXT("None"))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is invalid"));
		}
		if (UStaticMeshSocket* Existing = Mesh->FindSocket(*NewName))
		{
			if (Existing != Socket)
			{
				return FUnrealMCPResult::Error(TEXT("SocketExists"), FString::Printf(TEXT("Socket '%s' already exists"), *NewName));
			}
		}
	}

	const FString Tag = FUnrealMCPUtils::GetStringParam(Params, TEXT("tag"));
	const bool bTag = Params->HasField(TEXT("tag")) && !Tag.IsEmpty();
	if (!bLocation && !bRotation && !bScale && !bRename && !bTag)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one socket field is required"));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	FUnrealMCPUtils::PrepareTransactional(Socket);
	if (bLocation)
	{
		Socket->RelativeLocation = Location;
	}
	if (bRotation)
	{
		Socket->RelativeRotation = Rotation;
	}
	if (bScale)
	{
		Socket->RelativeScale = Scale;
	}
	if (bRename)
	{
		Socket->SocketName = *NewName;
	}
	if (bTag)
	{
		Socket->Tag = Tag;
	}

	TSharedPtr<FJsonObject> Payload = _StaticMeshHandler::SocketToJson(Socket, _StaticMeshHandler::FindSocketIndex(Mesh, Socket));
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, Payload);
}

FUnrealMCPResult FUnrealMCPStaticMeshHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UStaticMesh* Mesh = FUnrealMCPUtils::LoadExactAsset<UStaticMesh>(Params, TEXT("NotStaticMesh"), Code, Error);
	if (!Mesh)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bResolution = false;
	bool bCoordinate = false;
	bool bLodForCollision = false;
	int32 Resolution = 0;
	int32 Coordinate = 0;
	int32 LodForCollision = 0;
	if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("lightmap_resolution"), bResolution, Resolution, Error)
		|| !FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("lightmap_coordinate_index"), bCoordinate, Coordinate, Error)
		|| !FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("lod_for_collision"), bLodForCollision, LodForCollision, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	const bool bCollision = Params->HasField(TEXT("collision_complexity"));
	ECollisionTraceFlag CollisionFlag = CTF_UseDefault;
	if (bCollision)
	{
		const FString Complexity = FUnrealMCPUtils::GetStringParam(Params, TEXT("collision_complexity"));
		if (!_StaticMeshHandler::CollisionFlagFromString(Complexity, CollisionFlag))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("Unknown collision_complexity '%s'"), *Complexity));
		}
	}
	if (!bResolution && !bCoordinate && !bLodForCollision && !bCollision)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one setting is required"));
	}
	if (bResolution && (Resolution < 1 || Resolution > 4096))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("lightmap_resolution must be from 1 to 4096"));
	}
	if (bCoordinate && Coordinate < 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("lightmap_coordinate_index must be >= 0"));
	}
	if (bCoordinate)
	{
		const int32 TexCoordCount = _StaticMeshHandler::CountTexCoords(Mesh, 0);
		if (TexCoordCount > 0 && Coordinate >= TexCoordCount)
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				FString::Printf(TEXT("lightmap_coordinate_index must be less than %d"), TexCoordCount));
		}
	}
	if (bLodForCollision && (LodForCollision < 0 || LodForCollision >= _StaticMeshHandler::CountLods(Mesh)))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("lod_for_collision must refer to an existing LOD"));
	}

	UBodySetup* BodySetup = Mesh->GetBodySetup();
	if (bCollision && !BodySetup)
	{
		return FUnrealMCPResult::Error(TEXT("BodySetupMissing"), TEXT("Static mesh has no body setup"));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Mesh, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	if (bResolution)
	{
		Mesh->SetLightMapResolution(Resolution);
	}
	if (bCoordinate)
	{
		Mesh->SetLightMapCoordinateIndex(Coordinate);
	}
	if (bResolution || bCoordinate)
	{
		Mesh->SetLightingGuid();
	}
	if (bLodForCollision)
	{
		Mesh->LODForCollision = LodForCollision;
	}

	bool bPhysicsMeshes = true;
	if (bCollision && BodySetup->CollisionTraceFlag != CollisionFlag)
	{
		FUnrealMCPUtils::PrepareTransactional(BodySetup);
		BodySetup->CollisionTraceFlag = CollisionFlag;
		BodySetup->InvalidatePhysicsData();
		BodySetup->CreatePhysicsMeshes();
		bPhysicsMeshes = !BodySetup->bFailedToCreatePhysicsMeshes;
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Mesh->GetPathName());
	Payload->SetNumberField(TEXT("lightmap_resolution"), Mesh->GetLightMapResolution());
	Payload->SetNumberField(TEXT("lightmap_coordinate_index"), Mesh->GetLightMapCoordinateIndex());
	Payload->SetNumberField(TEXT("lod_for_collision"), Mesh->LODForCollision);
	Payload->SetStringField(
		TEXT("collision_complexity"),
		BodySetup ? _StaticMeshHandler::CollisionFlagToString(BodySetup->CollisionTraceFlag) : FString());
	if (bCollision)
	{
		Payload->SetBoolField(TEXT("physics_meshes"), bPhysicsMeshes);
	}
	return FUnrealMCPUtils::FinishAssetWrite(Mesh, Params, Payload);
}
