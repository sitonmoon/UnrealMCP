#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

struct FUnrealMCPResult
{
	bool bOk = true;
	FString ErrorCode;
	FString ErrorMessage;
	TSharedPtr<FJsonObject> Payload;

	static FUnrealMCPResult Ok(const TSharedPtr<FJsonObject>& InPayload = nullptr)
	{
		FUnrealMCPResult Result;
		Result.bOk = true;
		Result.Payload = InPayload.IsValid() ? InPayload : MakeShared<FJsonObject>();
		return Result;
	}

	static FUnrealMCPResult Error(const FString& InCode, const FString& InMessage, const TSharedPtr<FJsonObject>& InDetails = nullptr)
	{
		FUnrealMCPResult Result;
		Result.bOk = false;
		Result.ErrorCode = InCode;
		Result.ErrorMessage = InMessage;
		Result.Payload = InDetails;
		return Result;
	}
};

class IUnrealMCPHandler
{
public:
	virtual ~IUnrealMCPHandler() {}

	virtual FString GetNamespace() const = 0;
	virtual FUnrealMCPResult Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params) = 0;
};
