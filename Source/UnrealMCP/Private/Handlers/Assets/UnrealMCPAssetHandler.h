#pragma once

#include "CoreMinimal.h"
#include "AssetRegistry/AssetData.h"
#include "IUnrealMCPHandler.h"

class UObject;

class FUnrealMCPAssetHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("asset"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleSearch(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSearchByProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleLocate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetReferences(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetReferenceReport(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetDeletePlan(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMove(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRename(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDuplicate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDuplicateMany(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDuplicateFolder(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDelete(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleExists(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDeleteMany(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSaveDirty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleFixupRedirectors(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleList(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreateFolder(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameFolder(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMoveFolder(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMoveMany(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameMany(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListEditors(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCloseEditors(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDeleteFolder(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSave(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListDirty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleReload(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListCollections(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListCollectionAssets(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreateCollection(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCollectionAdd(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCollectionRemove(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRenameCollection(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDeleteCollection(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleReparentCollection(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetTags(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetTags(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetFolderReferences(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleResave(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetProperties(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetProperties(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult RelocateAsset(const FAssetData& AssetData, UObject* Asset, const FString& NewPackagePath, const FString& NewAssetName) const;
};
