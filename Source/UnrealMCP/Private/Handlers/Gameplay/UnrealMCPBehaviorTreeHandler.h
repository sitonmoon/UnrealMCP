#pragma once

#include "CoreMinimal.h"
#include "IUnrealMCPHandler.h"

class FUnrealMCPBehaviorTreeHandler : public IUnrealMCPHandler
{
public:
	virtual FString GetNamespace() const override { return TEXT("behaviortree"); }
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) override;

private:
	FUnrealMCPResult HandleCreate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetBlackboard(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListNodeClasses(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetTree(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleListNodes(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleMoveNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetNodeProperty(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetNodeBlackboardKey(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddDecorator(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddService(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddCompositeDecorator(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddInnerDecorator(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAddLogicNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetCompositeDecorator(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleValidate(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleAutoArrange(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleGetRuntime(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleDuplicateNode(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleBuild(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleExport(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetNodePropertiesMany(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleRemoveAuxiliary(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleReorderAuxiliary(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetNodeBlackboardKeysMany(const TSharedPtr<FJsonObject>& Params) const;
	FUnrealMCPResult HandleSetRuntimeBlackboard(const TSharedPtr<FJsonObject>& Params) const;
};
