#include "Server/UnrealMCPTcpServer.h"

#include "Common/TcpListener.h"
#include "Common/TcpSocketBuilder.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/RunnableThread.h"
#include "Handlers/Animation/UnrealMCPAnimBlueprintHandler.h"
#include "Handlers/Animation/UnrealMCPAnimHandler.h"
#include "Handlers/Assets/UnrealMCPAssetHandler.h"
#include "Handlers/Assets/UnrealMCPAudioHandler.h"
#include "Handlers/Gameplay/UnrealMCPBehaviorTreeHandler.h"
#include "Handlers/Gameplay/UnrealMCPBlackboardHandler.h"
#include "Handlers/Rendering/UnrealMCPParticleHandler.h"
#include "Handlers/Assets/UnrealMCPImportHandler.h"
#include "Handlers/Blueprints/UnrealMCPBlueprintHandler.h"
#include "Handlers/Core/UnrealMCPConsoleHandler.h"
#include "Handlers/Assets/UnrealMCPCurveHandler.h"
#include "Handlers/Assets/UnrealMCPCurveTableHandler.h"
#include "Handlers/Assets/UnrealMCPDataAssetHandler.h"
#include "Handlers/Assets/UnrealMCPDataTableHandler.h"
#include "Handlers/Core/UnrealMCPEditorHandler.h"
#include "Handlers/Assets/UnrealMCPEnumHandler.h"
#include "Handlers/Gameplay/UnrealMCPGasHandler.h"
#include "Handlers/Core/UnrealMCPInputHandler.h"
#include "Handlers/Levels/UnrealMCPLevelHandler.h"
#include "Handlers/Rendering/UnrealMCPMaterialHandler.h"
#include "Handlers/Core/UnrealMCPMessageLogHandler.h"
#include "Handlers/Rendering/UnrealMCPMpcHandler.h"
#include "Handlers/Rendering/UnrealMCPNiagaraHandler.h"
#include "Handlers/Rendering/UnrealMCPVectorFieldHandler.h"
#include "Handlers/Core/UnrealMCPPerfHandler.h"
#include "Handlers/Levels/UnrealMCPPieHandler.h"
#include "Handlers/Meshes/UnrealMCPPhysicsAssetHandler.h"
#include "Handlers/Meshes/UnrealMCPPoseAssetHandler.h"
#include "Handlers/Assets/UnrealMCPSourceControlHandler.h"
#include "Handlers/Meshes/UnrealMCPSkeletalMeshHandler.h"
#include "Handlers/Animation/UnrealMCPSequencerHandler.h"
#include "Handlers/Meshes/UnrealMCPStaticMeshHandler.h"
#include "Handlers/Assets/UnrealMCPStringTableHandler.h"
#include "Handlers/Assets/UnrealMCPStructHandler.h"
#include "Handlers/Rendering/UnrealMCPRenderTarget2DHandler.h"
#include "Handlers/Rendering/UnrealMCPRenderTargetCubeHandler.h"
#include "Handlers/Rendering/UnrealMCPTexture2DArrayHandler.h"
#include "Handlers/Rendering/UnrealMCPTexture2DHandler.h"
#include "Handlers/Rendering/UnrealMCPTextureCubeHandler.h"
#include "Handlers/Rendering/UnrealMCPTextureLightProfileHandler.h"
#include "Handlers/Rendering/UnrealMCPVolumeTextureHandler.h"
#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"
#include "Interfaces/IPv4/IPv4Endpoint.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Server/UnrealMCPDispatcher.h"
#include "Sockets.h"
#include "SocketSubsystem.h"
#include "UnrealMCPSettings.h"
#include "Utils/UnrealMCPUtils.h"

namespace _TcpServer
{
	const int32 GMaxMessageBytes = 16 * 1024 * 1024;
	const int32 GMinListenPort = 11000;
	const int32 GMaxListenPort = 25000;
	const int32 GMaxPortAttempts = 128;

	FString GetPortFilePath()
	{
		return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("UnrealMCPPort.txt"));
	}

	bool ReadPortFilePid(uint32& OutPid)
	{
		FString Content;
		if (!FFileHelper::LoadFileToString(Content, *GetPortFilePath()))
		{
			return false;
		}

		TArray<FString> Lines;
		Content.ParseIntoArrayLines(Lines);
		for (FString Line : Lines)
		{
			Line.TrimStartAndEndInline();
			FString Key;
			FString Value;
			if (!Line.Split(TEXT("="), &Key, &Value))
			{
				continue;
			}
			Key.TrimStartAndEndInline();
			Value.TrimStartAndEndInline();
			if (Key.Equals(TEXT("pid"), ESearchCase::IgnoreCase))
			{
				OutPid = static_cast<uint32>(FCString::Atoi64(*Value));
				return OutPid > 0;
			}
		}
		return false;
	}

	bool IsPeerStillConnected(FSocket* Socket)
	{
		if (!Socket)
		{
			return false;
		}

		const TSharedRef<FInternetAddr> Peer = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->CreateInternetAddr();
		return Socket->GetPeerAddress(*Peer);
	}

	bool RecvAll(FSocket* Socket, uint8* Buffer, int32 Length)
	{
		int32 TotalRead = 0;
		while (TotalRead < Length)
		{
			// Wait timeout is idle time. The Python client keeps this socket and sends the next
			// call on it. Treating idle as EOF exits the read loop while the TCP connection stays
			// open, so later requests are written with nobody reading them.
			if (!Socket->Wait(ESocketWaitConditions::WaitForRead, FTimespan::FromSeconds(1)))
			{
				if (!IsPeerStillConnected(Socket))
				{
					return false;
				}
				continue;
			}

			int32 BytesRead = 0;
			if (!Socket->Recv(Buffer + TotalRead, Length - TotalRead, BytesRead) || BytesRead <= 0)
			{
				return false;
			}
			TotalRead += BytesRead;
		}
		return true;
	}

	bool SendAll(FSocket* Socket, const uint8* Buffer, int32 Length)
	{
		int32 TotalSent = 0;
		while (TotalSent < Length)
		{
			int32 BytesSent = 0;
			if (!Socket->Send(Buffer + TotalSent, Length - TotalSent, BytesSent) || BytesSent <= 0)
			{
				return false;
			}
			TotalSent += BytesSent;
		}
		return true;
	}

	bool RecvMessage(FSocket* Socket, FString& OutMessage)
	{
		uint8 Header[4];
		if (!RecvAll(Socket, Header, 4))
		{
			return false;
		}

		const uint32 Length =
			(static_cast<uint32>(Header[0]) << 24) |
			(static_cast<uint32>(Header[1]) << 16) |
			(static_cast<uint32>(Header[2]) << 8) |
			static_cast<uint32>(Header[3]);

		if (Length == 0 || Length > static_cast<uint32>(GMaxMessageBytes))
		{
			return false;
		}

		TArray<uint8> Buffer;
		Buffer.SetNumUninitialized(static_cast<int32>(Length) + 1);
		if (!RecvAll(Socket, Buffer.GetData(), static_cast<int32>(Length)))
		{
			return false;
		}
		Buffer[Length] = 0;

		FUTF8ToTCHAR Converter(reinterpret_cast<const ANSICHAR*>(Buffer.GetData()));
		OutMessage = FString(Converter.Get());
		return true;
	}

	bool SendMessage(FSocket* Socket, const FString& Message)
	{
		const FTCHARToUTF8 Converter(*Message);
		const int32 Length = Converter.Length();
		if (Length <= 0 || Length > GMaxMessageBytes)
		{
			return false;
		}

		uint8 Header[4];
		Header[0] = static_cast<uint8>((Length >> 24) & 0xFF);
		Header[1] = static_cast<uint8>((Length >> 16) & 0xFF);
		Header[2] = static_cast<uint8>((Length >> 8) & 0xFF);
		Header[3] = static_cast<uint8>(Length & 0xFF);

		if (!SendAll(Socket, Header, 4))
		{
			return false;
		}
		return SendAll(Socket, reinterpret_cast<const uint8*>(Converter.Get()), Length);
	}
}

class FUnrealMCPClientRunnable : public FRunnable, public TSharedFromThis<FUnrealMCPClientRunnable>
{
public:
	FUnrealMCPClientRunnable(FSocket* InSocket, TSharedPtr<FUnrealMCPDispatcher> InDispatcher, float InTimeoutSeconds)
		: Socket(InSocket)
		, Dispatcher(InDispatcher)
		, TimeoutSeconds(InTimeoutSeconds)
	{
	}

	virtual ~FUnrealMCPClientRunnable()
	{
		Stop();
		if (Thread)
		{
			Thread->Kill(true);
			delete Thread;
			Thread = nullptr;
		}
		DestroySocket();
	}

	void Start()
	{
		Thread = FRunnableThread::Create(this, TEXT("UnrealMCPClient"), 0, TPri_BelowNormal);
	}

	virtual uint32 Run() override
	{
		if (Socket)
		{
			Socket->SetNoDelay(true);
		}

		while (!bStop && Socket && Dispatcher.IsValid())
		{
			FString Request;
			if (!_TcpServer::RecvMessage(Socket, Request))
			{
				break;
			}

			const FString Response = Dispatcher->DispatchOnGameThread(Request, TimeoutSeconds);
			if (!_TcpServer::SendMessage(Socket, Response))
			{
				break;
			}
		}

		UE_LOG(LogUnrealMCP, Log, TEXT("MCP client read loop ended"));
		if (Socket)
		{
			Socket->Close();
		}

		bFinished = true;
		return 0;
	}

	virtual void Stop() override
	{
		bStop = true;
		if (Socket)
		{
			Socket->Close();
		}
	}

	bool IsFinished() const
	{
		return bFinished;
	}

private:
	void DestroySocket()
	{
		if (Socket)
		{
			Socket->Close();
			ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(Socket);
			Socket = nullptr;
		}
	}

	FSocket* Socket = nullptr;
	TSharedPtr<FUnrealMCPDispatcher> Dispatcher;
	float TimeoutSeconds = 60.f;
	FRunnableThread* Thread = nullptr;
	FThreadSafeBool bStop;
	FThreadSafeBool bFinished;
};

FUnrealMCPTcpServer::FUnrealMCPTcpServer()
{
	Dispatcher = MakeShared<FUnrealMCPDispatcher>();
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPAssetHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPImportHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPAudioHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPBehaviorTreeHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPBlackboardHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPParticleHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPDataTableHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPDataAssetHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPBlueprintHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPConsoleHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPSourceControlHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPStructHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPEnumHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPGasHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPInputHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPLevelHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPPieHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPPhysicsAssetHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPPoseAssetHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPWidgetHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPAnimHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPAnimBlueprintHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPMaterialHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPMpcHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPNiagaraHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPVectorFieldHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPStaticMeshHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPStringTableHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPSkeletalMeshHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPTexture2DHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPTextureCubeHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPTexture2DArrayHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPVolumeTextureHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPTextureLightProfileHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPRenderTarget2DHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPRenderTargetCubeHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPCurveHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPCurveTableHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPSequencerHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPMessageLogHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPPerfHandler>());
	Dispatcher->RegisterHandler(MakeShared<FUnrealMCPEditorHandler>());
}

FUnrealMCPTcpServer::~FUnrealMCPTcpServer()
{
	Stop();
}

bool FUnrealMCPTcpServer::Start()
{
	if (Listener.IsValid())
	{
		return true;
	}

	const UUnrealMCPSettings* Settings = GetDefault<UUnrealMCPSettings>();
	FIPv4Address BindAddress;
	if (!FIPv4Address::Parse(Settings->BindAddress, BindAddress))
	{
		BindAddress = FIPv4Address::InternalLoopback;
	}

	const int32 PortSpan = _TcpServer::GMaxListenPort - _TcpServer::GMinListenPort + 1;
	const int32 StartOffset = FMath::RandRange(0, PortSpan - 1);
	uint16 ChosenPort = 0;

	for (int32 Attempt = 0; Attempt < _TcpServer::GMaxPortAttempts; ++Attempt)
	{
		const uint16 Port = static_cast<uint16>(_TcpServer::GMinListenPort + ((StartOffset + Attempt) % PortSpan));
		FSocket* Candidate = FTcpSocketBuilder(TEXT("UnrealMCP"))
			.AsReusable(false)
			.BoundToEndpoint(FIPv4Endpoint(BindAddress, Port))
			.Listening(8)
			.WithSendBufferSize(2 * 1024 * 1024);
		if (Candidate)
		{
			ListenSocket = Candidate;
			ChosenPort = Port;
			break;
		}
	}

	if (!ListenSocket)
	{
		UE_LOG(LogUnrealMCP, Error, TEXT("Failed to bind an idle TCP port in [%d, %d]"), _TcpServer::GMinListenPort, _TcpServer::GMaxListenPort);
		RemovePortFileIfOwned();
		return false;
	}

	Listener = MakeUnique<FTcpListener>(*ListenSocket, FTimespan::FromMilliseconds(200), false);
	Listener->OnConnectionAccepted().BindRaw(this, &FUnrealMCPTcpServer::HandleConnection);

	WritePortFile(ChosenPort);
	bRunning = true;
	UE_LOG(LogUnrealMCP, Log, TEXT("UnrealMCP listening on %s:%d (pid %u)"), *BindAddress.ToString(), ChosenPort, FPlatformProcess::GetCurrentProcessId());
	return true;
}

void FUnrealMCPTcpServer::Stop()
{
	bRunning = false;
	if (Listener.IsValid())
	{
		Listener->Stop();
		Listener.Reset();
	}
	DestroyListenSocket();
	RemovePortFileIfOwned();

	TArray<TSharedPtr<FUnrealMCPClientRunnable>> LocalClients;
	{
		FScopeLock Lock(&ClientsCS);
		LocalClients = MoveTemp(Clients);
	}
	for (const TSharedPtr<FUnrealMCPClientRunnable>& Client : LocalClients)
	{
		if (Client.IsValid())
		{
			Client->Stop();
		}
	}
}

void FUnrealMCPTcpServer::DestroyListenSocket()
{
	if (ListenSocket)
	{
		ListenSocket->Close();
		ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM)->DestroySocket(ListenSocket);
		ListenSocket = nullptr;
	}
}

void FUnrealMCPTcpServer::WritePortFile(uint16 Port) const
{
	const uint32 Pid = FPlatformProcess::GetCurrentProcessId();
	const FString Path = _TcpServer::GetPortFilePath();
	const FString Content = FString::Printf(TEXT("port=%u\npid=%u\n"), static_cast<uint32>(Port), Pid);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(Path), true);
	if (!FFileHelper::SaveStringToFile(Content, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogUnrealMCP, Warning, TEXT("Failed to write port file %s"), *Path);
	}
}

void FUnrealMCPTcpServer::RemovePortFileIfOwned() const
{
	uint32 FilePid = 0;
	if (!_TcpServer::ReadPortFilePid(FilePid) || FilePid != FPlatformProcess::GetCurrentProcessId())
	{
		return;
	}
	IFileManager::Get().Delete(*_TcpServer::GetPortFilePath());
}

bool FUnrealMCPTcpServer::IsRunning() const
{
	return bRunning && Listener.IsValid() && Listener->IsActive();
}

bool FUnrealMCPTcpServer::HandleConnection(FSocket* ClientSocket, const FIPv4Endpoint& ClientEndpoint)
{
	if (!ClientSocket || !bRunning)
	{
		return false;
	}

	UE_LOG(LogUnrealMCP, Verbose, TEXT("Accepted MCP connection from %s"), *ClientEndpoint.ToString());
	PurgeFinishedClients();

	const UUnrealMCPSettings* Settings = GetDefault<UUnrealMCPSettings>();
	TSharedPtr<FUnrealMCPClientRunnable> Client = MakeShared<FUnrealMCPClientRunnable>(
		ClientSocket,
		Dispatcher,
		Settings->RequestTimeoutSeconds);
	Client->Start();

	FScopeLock Lock(&ClientsCS);
	Clients.Add(Client);
	return true;
}

void FUnrealMCPTcpServer::PurgeFinishedClients()
{
	FScopeLock Lock(&ClientsCS);
	Clients.RemoveAll([](const TSharedPtr<FUnrealMCPClientRunnable>& Client)
	{
		return !Client.IsValid() || Client->IsFinished();
	});
}
