#include "UnrealMCP.h"

#include "Server/UnrealMCPTcpServer.h"
#include "UnrealMCPSettings.h"
#include "Utils/UnrealMCPUtils.h"

#define LOCTEXT_NAMESPACE "FUnrealMCPModule"

void FUnrealMCPModule::StartupModule()
{
	const UUnrealMCPSettings* Settings = GetDefault<UUnrealMCPSettings>();
	if (Settings && Settings->bAutoStart)
	{
		TcpServer = MakeUnique<FUnrealMCPTcpServer>();
		if (!TcpServer->Start())
		{
			UE_LOG(LogUnrealMCP, Error, TEXT("UnrealMCP TCP server failed to start"));
			TcpServer.Reset();
		}
	}
}

void FUnrealMCPModule::ShutdownModule()
{
	if (TcpServer.IsValid())
	{
		TcpServer->Stop();
		TcpServer.Reset();
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FUnrealMCPModule, UnrealMCP)
