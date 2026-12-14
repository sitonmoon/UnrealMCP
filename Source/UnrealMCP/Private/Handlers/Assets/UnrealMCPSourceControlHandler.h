#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

struct FSourceControlState;
class UPackage;

class FUnrealMCPSourceControlHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("sourcecontrol"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleGetProvider(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetStatus(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetOpened(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleCheckout(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRevert(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSync(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSyncDirectory(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSubmit(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetHistory(const TSharedPtr<FJsonObject>& Params) const;

	static bool EnsureAvailable(FString& OutError);
	static TArray<FString> CollectPaths(const TSharedPtr<FJsonObject>& Params, FString& OutError);
	static TSharedPtr<FJsonObject> ProviderToJson();
	static TSharedPtr<FJsonObject> StateToJson(const FString& RequestedPath, const FSourceControlState& State);
	static FString SummarizeState(const FSourceControlState& State);
	static UPackage* GetEditorWorldPackage();
	static UPackage* FindLoadedPackageForPath(const FString& PathOrFilename);
	static void CollectLoadedPackagesForPaths(const TArray<FString>& Paths, TArray<UPackage*>& OutLoadedPackages);
	static void PreparePackagesForRevert(const TArray<UPackage*>& LoadedPackages);
	static void ReloadAndUnloadPackagesAfterRevert(TArray<UPackage*> LoadedPackages, TArray<TSharedPtr<FJsonValue>>& OutReloaded, TArray<TSharedPtr<FJsonValue>>& OutUnloaded, TArray<TSharedPtr<FJsonValue>>& OutSkipped);
};
