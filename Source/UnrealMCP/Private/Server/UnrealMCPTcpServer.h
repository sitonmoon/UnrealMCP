#pragma once

#include "CoreMinimal.h"
#include "HAL/Runnable.h"
#include "HAL/ThreadSafeBool.h"

class FSocket;
class FTcpListener;
class FUnrealMCPDispatcher;
class FUnrealMCPClientRunnable;
struct FIPv4Endpoint;

class FUnrealMCPTcpServer
{
public:
	FUnrealMCPTcpServer();
	~FUnrealMCPTcpServer();

	bool Start();
	void Stop();
	bool IsRunning() const;

private:
	bool HandleConnection(FSocket* ClientSocket, const FIPv4Endpoint& ClientEndpoint);
	void PurgeFinishedClients();
	void DestroyListenSocket();
	void WritePortFile(uint16 Port) const;
	void RemovePortFileIfOwned() const;

	TSharedPtr<FUnrealMCPDispatcher> Dispatcher;
	TUniquePtr<FTcpListener> Listener;
	FSocket* ListenSocket = nullptr;
	FCriticalSection ClientsCS;
	TArray<TSharedPtr<FUnrealMCPClientRunnable>> Clients;
	FThreadSafeBool bRunning;
};
