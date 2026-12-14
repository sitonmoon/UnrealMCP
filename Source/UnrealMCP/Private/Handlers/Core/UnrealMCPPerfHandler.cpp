#include "Handlers/Core/UnrealMCPPerfHandler.h"

#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Containers/Ticker.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMemory.h"
#include "Misc/App.h"
#include "Misc/DateTime.h"
#include "Misc/OutputDevice.h"
#include "Misc/Paths.h"
#include "Misc/Timespan.h"
#include "ProfilingDebugging/CsvProfiler.h"
#include "ProfilingDebugging/ResourceSize.h"
#include "RenderCore.h"
#include "UObject/UObjectArray.h"
#include "UObject/UObjectIterator.h"
#include "UnrealClient.h"
#include "Utils/UnrealMCPUtils.h"

#if CSV_PROFILER
#include "Async/Future.h"
#endif

extern ENGINE_API float GAverageFPS;
extern ENGINE_API float GAverageMS;

namespace _PerfHandler
{
	constexpr int32 MaxStoredFrames = 200000;
	constexpr int32 MaxHitchSamples = 200000;

	struct HitchSample
	{
		int32 FrameIndex = 0;
		float OffsetMs = 0.0f;
		float FrameMs = 0.0f;
		float GameMs = 0.0f;
		float RenderMs = 0.0f;
		float RhiMs = 0.0f;
	};

	struct ClassStats
	{
		int32 Actors = 0;
		int32 Ticking = 0;
		int32 Components = 0;
		int32 TickingComponents = 0;
	};

	struct AssetRow
	{
		FString Path;
		FString ClassName;
		int64 Bytes = 0;
		int64 DiskBytes = 0;
	};

	struct AssetClassStats
	{
		int32 Count = 0;
		int64 Bytes = 0;
		int64 DiskBytes = 0;
	};

	struct MarkerSample
	{
		FString Name;
		float OffsetMs = 0.0f;
		int32 Frame = 0;
	};

	FString Iso(const FDateTime& Value)
	{
		return Value.ToIso8601();
	}

	FString LocalIso(const FDateTime& Value)
	{
		return FString::Printf(
			TEXT("%04d-%02d-%02dT%02d:%02d:%02d.%03d"),
			Value.GetYear(),
			Value.GetMonth(),
			Value.GetDay(),
			Value.GetHour(),
			Value.GetMinute(),
			Value.GetSecond(),
			Value.GetMillisecond());
	}

	FString ResolveMode(bool& bOutPieRunning, UWorld*& OutWorld)
	{
		bOutPieRunning = false;
		OutWorld = nullptr;
		if (!GEditor)
		{
			return TEXT("editor");
		}
		if (GEditor->PlayWorld)
		{
			bOutPieRunning = true;
			OutWorld = GEditor->PlayWorld;
			return GEditor->IsSimulateInEditorInProgress() ? TEXT("simulate") : TEXT("play");
		}
		OutWorld = GEditor->GetEditorWorldContext().World();
		return TEXT("editor");
	}

	float Percentile(const TArray<float>& Sorted, double Percent)
	{
		const int32 Rank = FMath::Max(1, FMath::CeilToInt(Percent / 100.0 * Sorted.Num()));
		return Sorted[FMath::Min(Rank, Sorted.Num()) - 1];
	}

	TSharedPtr<FJsonObject> StatsJson(TArray<float> Values)
	{
		Values.Sort();
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("count"), Values.Num());
		if (Values.Num() == 0)
		{
			Json->SetNumberField(TEXT("min"), 0);
			Json->SetNumberField(TEXT("avg"), 0);
			Json->SetNumberField(TEXT("p50"), 0);
			Json->SetNumberField(TEXT("p95"), 0);
			Json->SetNumberField(TEXT("p99"), 0);
			Json->SetNumberField(TEXT("max"), 0);
			return Json;
		}
		double Sum = 0.0;
		for (const float Value : Values)
		{
			Sum += Value;
		}
		Json->SetNumberField(TEXT("min"), Values[0]);
		Json->SetNumberField(TEXT("avg"), Sum / Values.Num());
		Json->SetNumberField(TEXT("p50"), Percentile(Values, 50.0));
		Json->SetNumberField(TEXT("p95"), Percentile(Values, 95.0));
		Json->SetNumberField(TEXT("p99"), Percentile(Values, 99.0));
		Json->SetNumberField(TEXT("max"), Values.Last());
		return Json;
	}

	TSharedPtr<FJsonObject> TimeWindowJson(
		const FDateTime& StartUtc,
		const FDateTime& EndUtc,
		const FDateTime& StartLocal,
		const FDateTime& EndLocal)
	{
		TSharedPtr<FJsonObject> Window = MakeShared<FJsonObject>();
		Window->SetStringField(TEXT("start_utc"), Iso(StartUtc));
		Window->SetStringField(TEXT("end_utc"), Iso(EndUtc));
		Window->SetStringField(TEXT("start_local"), LocalIso(StartLocal));
		Window->SetStringField(TEXT("end_local"), LocalIso(EndLocal));
		return Window;
	}

	FString AssetDirectory(const FString& Path)
	{
		TArray<FString> Parts;
		Path.ParseIntoArray(Parts, TEXT("/"), true);
		if (Parts.Num() >= 2)
		{
			return FString::Printf(TEXT("/%s/%s"), *Parts[0], *Parts[1]);
		}
		if (Parts.Num() == 1)
		{
			return FString::Printf(TEXT("/%s"), *Parts[0]);
		}
		return Path;
	}

	FViewportClient* StatViewportClient()
	{
		// During PIE the player looks at the game viewport, and the capture toggles its
		// stat groups there; keep the stat tools on the same client.
		if (GEditor && GEditor->IsPlaySessionInProgress() && GEngine && GEngine->GameViewport)
		{
			return GEngine->GameViewport;
		}
		if (GStatProcessingViewportClient)
		{
			return GStatProcessingViewportClient;
		}
		if (GEditor)
		{
			FViewport* Viewport = GEditor->GetActiveViewport();
			if (Viewport)
			{
				return Viewport->GetClient();
			}
		}
		return GEngine ? GEngine->GameViewport : nullptr;
	}

	FString CsvFolder()
	{
		return FPaths::ProfilingDir() / TEXT("CSV");
	}

	FString StatFolder()
	{
		return FPaths::ProfilingDir() / TEXT("UnrealStats");
	}

	struct AssetMemoryCache
	{
		bool bValid = false;
		FString Signature;
		double CapturedAt = 0.0;
		FString StoppedReason;
		int32 Scanned = 0;
		int32 Matched = 0;
		int32 WithSize = 0;
		int64 TotalBytes = 0;
		int64 TotalDiskBytes = 0;
		TArray<AssetRow> Assets;
		TMap<FString, AssetClassStats> Classes;
		TMap<FString, AssetClassStats> Directories;
	};


	struct WorldStatsCache
	{
		bool bValid = false;
		FString Signature;
		double CapturedAt = 0.0;
		FString StoppedReason;
		int32 ActorsTotal = 0;
		int32 ActorsMatched = 0;
		int32 TickingMatched = 0;
		int32 ComponentsTotal = 0;
		int32 TickingComponentsTotal = 0;
		TMap<FString, ClassStats> Classes;
		TMap<FString, ClassStats> LevelStats;
	};
}


struct FUnrealMCPPerfHandler::FState
{
	bool bRunning = false;
	bool bHasResult = false;
	double StartSeconds = 0.0;
	double StopSeconds = 0.0;
	double LastTickSeconds = 0.0;
	double WarmupSeconds = 2.0;
	double DurationSeconds = 10.0;
	double FrameThresholdMs = 50.0;
	int32 MaxHitches = 20;
	int32 MaxFrames = 60000;
	FDateTime StartUtc;
	FDateTime StartLocal;
	FDateTime EndUtc;
	FDateTime EndLocal;
	FString Mode;
	bool bPieRunning = false;
	FString StoppedReason;
	bool bThreadTimesAvailable = false;

	TArray<float> Offsets;
	TArray<float> FrameMs;
	TArray<float> GameMs;
	TArray<float> RenderMs;
	TArray<float> RhiMs;
	TArray<float> GpuMs;
	bool bIncludeGpu = false;
	bool bGpuAvailable = false;
	bool bStatUnitToggled = false;
	bool bStatUnitStartedByCapture = false;
	bool bStatUnitRestored = false;
	TArray<_PerfHandler::HitchSample> Hitches;
	int32 HitchesTotal = 0;
	TArray<_PerfHandler::MarkerSample> Markers;

	bool bCsvOwned = false;
	FString CsvFile;
#if CSV_PROFILER
	TOptional<TSharedFuture<FString>> CsvFuture;
#endif

	bool bStatRecording = false;
	FDateTime StatStartUtc;
	FString StatFile;

	_PerfHandler::WorldStatsCache WorldStatsCacheValue;
	_PerfHandler::AssetMemoryCache AssetMemoryCacheValue;
};

FUnrealMCPPerfHandler::FUnrealMCPPerfHandler()
	: State(MakeUnique<FState>())
{
}

FUnrealMCPPerfHandler::~FUnrealMCPPerfHandler()
{
	FinishCapture(TEXT("exit"));
	RemoveSamplingTicker();
#if CSV_PROFILER
	if (State->bCsvOwned)
	{
		FCsvProfiler::Get()->EndCapture();
		State->bCsvOwned = false;
	}
#endif
}

void FUnrealMCPPerfHandler::RemoveSamplingTicker()
{
	if (TickerHandle.IsValid())
	{
		FTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}
}

void FUnrealMCPPerfHandler::FinishCapture(const FString& Reason)
{
	if (!State->bRunning)
	{
		return;
	}
	if (State->bStatUnitToggled)
	{
		// Only undo our own enabling. If the user turned the group off during the
		// capture, running stat unit now would turn it back on.
		UGameViewportClient* GameViewport = GEngine ? GEngine->GameViewport : nullptr;
		UWorld* ExecWorld = GEditor
			? (GEditor->PlayWorld ? GEditor->PlayWorld : GEditor->GetEditorWorldContext().World())
			: nullptr;
		State->bStatUnitRestored = false;
		if (GameViewport && GameViewport->IsStatEnabled(TEXT("Unit")) && ExecWorld && GEngine)
		{
			FStringOutputDevice Output;
			FCommonViewportClient* PreviousClient = GStatProcessingViewportClient;
			GStatProcessingViewportClient = static_cast<FCommonViewportClient*>(GameViewport);
			GEngine->Exec(ExecWorld, TEXT("stat unit"), Output);
			GStatProcessingViewportClient = PreviousClient;
			State->bStatUnitRestored = !GameViewport->IsStatEnabled(TEXT("Unit"));
		}
		State->bStatUnitToggled = false;
	}
	State->bRunning = false;
	State->bHasResult = true;
	State->StopSeconds = FPlatformTime::Seconds();
	State->EndUtc = FDateTime::UtcNow();
	State->EndLocal = FDateTime::Now();
	State->StoppedReason = Reason;
}

bool FUnrealMCPPerfHandler::Tick(float DeltaSeconds)
{
	if (IsEngineExitRequested())
	{
		FinishCapture(TEXT("exit"));
		TickerHandle.Reset();
		return false;
	}
	if (!State->bRunning)
	{
		TickerHandle.Reset();
		return false;
	}

	const double Now = FPlatformTime::Seconds();
	const float FrameMs = static_cast<float>((Now - State->LastTickSeconds) * 1000.0);
	State->LastTickSeconds = Now;

	const double RecordElapsed = Now - State->StartSeconds - State->WarmupSeconds;
	if (RecordElapsed < 0.0)
	{
		return true;
	}

	const float GameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
	const float RenderMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
	const float RhiMs = FPlatformTime::ToMilliseconds(GRHIThreadTime);
	if (GameMs > 0.0f || RenderMs > 0.0f || RhiMs > 0.0f)
	{
		State->bThreadTimesAvailable = true;
	}

	const int32 FrameIndex = State->FrameMs.Num();
	State->Offsets.Add(static_cast<float>(RecordElapsed * 1000.0));
	State->FrameMs.Add(FrameMs);
	State->GameMs.Add(GameMs);
	State->RenderMs.Add(RenderMs);
	State->RhiMs.Add(RhiMs);
	if (State->bIncludeGpu)
	{
		const FStatUnitData* UnitData =
			(GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetStatUnitData() : nullptr;
		const float GpuMs = UnitData ? UnitData->RawGPUFrameTime[0] : 0.0f;
		State->GpuMs.Add(GpuMs);
		if (GpuMs > 0.0f)
		{
			State->bGpuAvailable = true;
		}
	}

	if (FrameMs >= State->FrameThresholdMs && State->Hitches.Num() < _PerfHandler::MaxHitchSamples)
	{
		_PerfHandler::HitchSample& Sample = State->Hitches.AddDefaulted_GetRef();
		Sample.FrameIndex = FrameIndex;
		Sample.OffsetMs = static_cast<float>(RecordElapsed * 1000.0);
		Sample.FrameMs = FrameMs;
		Sample.GameMs = GameMs;
		Sample.RenderMs = RenderMs;
		Sample.RhiMs = RhiMs;
	}
	if (FrameMs >= State->FrameThresholdMs)
	{
		State->HitchesTotal++;
	}

	if (State->FrameMs.Num() >= State->MaxFrames)
	{
		FinishCapture(TEXT("frames"));
		TickerHandle.Reset();
		return false;
	}
	if (RecordElapsed >= State->DurationSeconds)
	{
		FinishCapture(TEXT("duration"));
		TickerHandle.Reset();
		return false;
	}
	return true;
}

FUnrealMCPResult FUnrealMCPPerfHandler::Handle(
	const FString& Method,
	const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("snapshot"))
	{
		return HandleSnapshot(Params);
	}
	if (Method == TEXT("capture_start"))
	{
		return HandleCaptureStart(Params);
	}
	if (Method == TEXT("capture_status"))
	{
		return HandleCaptureStatus(Params);
	}
	if (Method == TEXT("capture_series"))
	{
		return HandleCaptureSeries(Params);
	}
	if (Method == TEXT("capture_phases"))
	{
		return HandleCapturePhases(Params);
	}
	if (Method == TEXT("capture_stop"))
	{
		return HandleCaptureStop(Params);
	}
	if (Method == TEXT("csv_start"))
	{
		return HandleCsvStart(Params);
	}
	if (Method == TEXT("csv_stop"))
	{
		return HandleCsvStop(Params);
	}
	if (Method == TEXT("stat_start"))
	{
		return HandleStatStart(Params);
	}
	if (Method == TEXT("stat_stop"))
	{
		return HandleStatStop(Params);
	}
	if (Method == TEXT("stat_group"))
	{
		return HandleStatGroup(Params);
	}
	if (Method == TEXT("world_stats"))
	{
		return HandleWorldStats(Params);
	}
	if (Method == TEXT("asset_memory"))
	{
		return HandleAssetMemory(Params);
	}
	if (Method == TEXT("marker"))
	{
		return HandleMarker(Params);
	}
	if (Method == TEXT("level_memory"))
	{
		return HandleLevelMemory(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleSnapshot(const TSharedPtr<FJsonObject>& Params)
{
	bool bPieRunning = false;
	UWorld* World = nullptr;
	const FString Mode = _PerfHandler::ResolveMode(bPieRunning, World);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("mode"), Mode);
	Payload->SetBoolField(TEXT("pie_running"), bPieRunning);

	TSharedPtr<FJsonObject> WorldJson = MakeShared<FJsonObject>();
	WorldJson->SetStringField(TEXT("name"), World ? World->GetName() : FString());
	WorldJson->SetStringField(
		TEXT("map"),
		World && World->GetOutermost() ? World->GetOutermost()->GetName() : FString());
	Payload->SetObjectField(TEXT("world"), WorldJson);

	const float FrameMs = static_cast<float>(FApp::GetDeltaTime() * 1000.0);
	const float GameMs = FPlatformTime::ToMilliseconds(GGameThreadTime);
	const float RenderMs = FPlatformTime::ToMilliseconds(GRenderThreadTime);
	const float RhiMs = FPlatformTime::ToMilliseconds(GRHIThreadTime);
	const bool bThreadTimes = GameMs > 0.0f || RenderMs > 0.0f || RhiMs > 0.0f;
	const float StaleLimitMs = FMath::Max(1000.0f, FrameMs * 10.0f);
	const bool bThreadTimesStale = bThreadTimes && FrameMs > 0.0f
		&& (GameMs > StaleLimitMs || RenderMs > StaleLimitMs);

	TSharedPtr<FJsonObject> Timing = MakeShared<FJsonObject>();
	Timing->SetNumberField(TEXT("fps"), GAverageFPS);
	Timing->SetNumberField(TEXT("avg_ms"), GAverageMS);
	Timing->SetNumberField(TEXT("frame_ms"), FrameMs);
	Timing->SetNumberField(TEXT("game_ms"), GameMs);
	Timing->SetNumberField(TEXT("render_ms"), RenderMs);
	Timing->SetNumberField(TEXT("rhi_ms"), RhiMs);
	Timing->SetBoolField(TEXT("thread_times_available"), bThreadTimes);
	Timing->SetBoolField(TEXT("thread_times_stale"), bThreadTimesStale);
	const FStatUnitData* UnitData =
		(GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetStatUnitData() : nullptr;
	const float GpuMs = UnitData ? UnitData->RawGPUFrameTime[0] : 0.0f;
	Timing->SetNumberField(TEXT("gpu_ms"), GpuMs);
	Timing->SetBoolField(TEXT("gpu_available"), GpuMs > 0.0f);
	Payload->SetObjectField(TEXT("timing"), Timing);

	const FPlatformMemoryStats MemoryStats = FPlatformMemory::GetStats();
	TSharedPtr<FJsonObject> Memory = MakeShared<FJsonObject>();
	Memory->SetNumberField(TEXT("available_physical_bytes"), static_cast<double>(MemoryStats.AvailablePhysical));
	Memory->SetNumberField(TEXT("available_virtual_bytes"), static_cast<double>(MemoryStats.AvailableVirtual));
	Memory->SetNumberField(TEXT("used_physical_bytes"), static_cast<double>(MemoryStats.UsedPhysical));
	Memory->SetNumberField(TEXT("peak_used_physical_bytes"), static_cast<double>(MemoryStats.PeakUsedPhysical));
	Memory->SetNumberField(TEXT("used_virtual_bytes"), static_cast<double>(MemoryStats.UsedVirtual));
	Memory->SetNumberField(TEXT("peak_used_virtual_bytes"), static_cast<double>(MemoryStats.PeakUsedVirtual));
	Payload->SetObjectField(TEXT("memory"), Memory);
	Payload->SetNumberField(TEXT("uobject_count"), GUObjectArray.GetObjectArrayNum());

	TSharedPtr<FJsonObject> Captures = MakeShared<FJsonObject>();
	Captures->SetBoolField(TEXT("sampling"), State->bRunning);
#if CSV_PROFILER
	Captures->SetBoolField(TEXT("csv_capturing"), FCsvProfiler::Get()->IsCapturing());
	Captures->SetStringField(TEXT("csv_file"), State->CsvFile);
#else
	Captures->SetBoolField(TEXT("csv_capturing"), false);
#endif
	Captures->SetBoolField(TEXT("stat_recording"), State->bStatRecording);
	Captures->SetStringField(TEXT("stat_file"), State->StatFile);
	Payload->SetObjectField(TEXT("captures"), Captures);

	if (!bThreadTimes)
	{
		Payload->SetStringField(
			TEXT("hint"),
			TEXT("No viewport thread counters yet; frame_ms is still valid but game/render/rhi times need a rendering viewport."));
	}
	else if (bThreadTimesStale)
	{
		Payload->SetStringField(
			TEXT("hint"),
			TEXT("Thread counters are from the last viewport frame and look stale; use perf_capture for per-frame thread times."));
	}
	else if (!bPieRunning)
	{
		Payload->SetStringField(
			TEXT("hint"),
			TEXT("PIE is not running; these are editor idle-frame numbers. Start PIE for gameplay profiling."));
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleCaptureStart(const TSharedPtr<FJsonObject>& Params)
{
	if (State->bRunning)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureAlreadyRunning"), TEXT("A frame capture is already running"));
	}

	const int32 WarmupSeconds = FUnrealMCPUtils::GetIntParam(Params, TEXT("warmup_seconds"), 2);
	const int32 DurationSeconds = FUnrealMCPUtils::GetIntParam(Params, TEXT("duration_seconds"), 10);
	const double ThresholdMs = FUnrealMCPUtils::GetNumberParam(Params, TEXT("hitch_threshold_ms"), 50.0);
	const int32 MaxHitches = FUnrealMCPUtils::GetIntParam(Params, TEXT("max_hitches"), 20);
	const int32 MaxFrames = FUnrealMCPUtils::GetIntParam(Params, TEXT("max_frames"), 60000);
	const bool bIncludeGpu = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_gpu"), false);
	if (WarmupSeconds < 0 || WarmupSeconds > 60)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("warmup_seconds must be 0-60"));
	}
	if (DurationSeconds < 1 || DurationSeconds > 300)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("duration_seconds must be 1-300"));
	}
	if (ThresholdMs < 1.0 || ThresholdMs > 10000.0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("hitch_threshold_ms must be 1-10000"));
	}
	if (MaxHitches < 1 || MaxHitches > 200)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("max_hitches must be 1-200"));
	}
	if (MaxFrames < 1 || MaxFrames > _PerfHandler::MaxStoredFrames)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			FString::Printf(TEXT("max_frames must be 1-%d"), _PerfHandler::MaxStoredFrames));
	}

	bool bPieRunning = false;
	UWorld* World = nullptr;
	State->Mode = _PerfHandler::ResolveMode(bPieRunning, World);
	State->bPieRunning = bPieRunning;
	State->WarmupSeconds = static_cast<double>(WarmupSeconds);
	State->DurationSeconds = static_cast<double>(DurationSeconds);
	State->FrameThresholdMs = ThresholdMs;
	State->MaxHitches = MaxHitches;
	State->MaxFrames = MaxFrames;
	State->bRunning = true;
	State->bHasResult = false;
	State->StoppedReason.Reset();
	State->bThreadTimesAvailable = false;
	State->HitchesTotal = 0;
	State->Hitches.Reset();
	State->Markers.Reset();
	State->Offsets.Reset();
	State->FrameMs.Reset();
	State->GameMs.Reset();
	State->RenderMs.Reset();
	State->RhiMs.Reset();
	State->GpuMs.Reset();
	State->bIncludeGpu = bIncludeGpu;
	State->bGpuAvailable = false;
	State->bStatUnitToggled = false;
	State->bStatUnitStartedByCapture = false;
	State->bStatUnitRestored = false;
	UGameViewportClient* GameViewport = GEngine ? GEngine->GameViewport : nullptr;
	if (bIncludeGpu && GameViewport)
	{
		if (!GameViewport->IsStatEnabled(TEXT("Unit")))
		{
			UWorld* ExecWorld = World
				? World
				: (GEditor ? GEditor->GetEditorWorldContext().World() : nullptr);
			if (ExecWorld && GEngine)
			{
				FStringOutputDevice Output;
				FCommonViewportClient* PreviousClient = GStatProcessingViewportClient;
				GStatProcessingViewportClient = static_cast<FCommonViewportClient*>(GameViewport);
				GEngine->Exec(ExecWorld, TEXT("stat unit"), Output);
				GStatProcessingViewportClient = PreviousClient;
				State->bStatUnitToggled = GameViewport->IsStatEnabled(TEXT("Unit"));
				State->bStatUnitStartedByCapture = State->bStatUnitToggled;
			}
		}
	}
	State->StartSeconds = FPlatformTime::Seconds();
	State->LastTickSeconds = State->StartSeconds;
	State->StartUtc = FDateTime::UtcNow();
	State->StartLocal = FDateTime::Now();

	RemoveSamplingTicker();
	TickerHandle = FTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateRaw(this, &FUnrealMCPPerfHandler::Tick),
		0.0f);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("started"), true);
	Payload->SetStringField(TEXT("mode"), State->Mode);
	Payload->SetBoolField(TEXT("pie_running"), bPieRunning);
	Payload->SetNumberField(TEXT("warmup_seconds"), WarmupSeconds);
	Payload->SetNumberField(TEXT("duration_seconds"), DurationSeconds);
	Payload->SetBoolField(TEXT("include_gpu"), bIncludeGpu);
	if (bIncludeGpu && !GameViewport)
	{
		Payload->SetStringField(
			TEXT("gpu_hint"),
			TEXT("GPU sampling needs a game viewport; start PIE to sample GPU time."));
	}
	else if (bIncludeGpu && !State->bStatUnitToggled)
	{
		Payload->SetStringField(TEXT("gpu_hint"), TEXT("stat unit was already enabled; GPU samples use the existing display state."));
	}
	if (!bPieRunning)
	{
		Payload->SetStringField(
			TEXT("hint"),
			TEXT("PIE is not running; the capture samples editor idle frames. Start PIE for gameplay numbers."));
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleCaptureStatus(const TSharedPtr<FJsonObject>& Params)
{
	TSharedPtr<FJsonObject> Sample = MakeShared<FJsonObject>();
	Sample->SetBoolField(TEXT("running"), State->bRunning);
	Sample->SetBoolField(TEXT("finished"), State->bHasResult && !State->bRunning);
	const double Now = State->bRunning ? FPlatformTime::Seconds() : State->StopSeconds;
	Sample->SetNumberField(
		TEXT("elapsed_seconds"),
		FMath::Max(0.0, Now - State->StartSeconds - State->WarmupSeconds));
	Sample->SetNumberField(TEXT("frames"), State->FrameMs.Num());
	Sample->SetNumberField(TEXT("hitches_total"), State->HitchesTotal);
	Sample->SetStringField(TEXT("stopped_reason"), State->StoppedReason);
	Sample->SetBoolField(TEXT("include_gpu"), State->bIncludeGpu);
	Sample->SetBoolField(TEXT("gpu_available"), State->bGpuAvailable);
	Sample->SetNumberField(TEXT("markers_total"), State->Markers.Num());

	TSharedPtr<FJsonObject> Csv = MakeShared<FJsonObject>();
#if CSV_PROFILER
	if (State->CsvFuture.IsSet() && State->CsvFuture->IsReady())
	{
		const FString FinishedFile = State->CsvFuture->Get();
		if (!FinishedFile.IsEmpty())
		{
			State->CsvFile = FPaths::ConvertRelativePathToFull(FinishedFile);
		}
		State->CsvFuture.Reset();
	}
	Csv->SetBoolField(TEXT("capturing"), FCsvProfiler::Get()->IsCapturing());
	Csv->SetBoolField(TEXT("writing"), State->CsvFuture.IsSet());
	Csv->SetStringField(TEXT("file"), State->CsvFile);
	Csv->SetBoolField(TEXT("owned"), State->bCsvOwned);
#else
	Csv->SetBoolField(TEXT("capturing"), false);
	Csv->SetBoolField(TEXT("writing"), false);
#endif

	TSharedPtr<FJsonObject> StatFile = MakeShared<FJsonObject>();
	StatFile->SetBoolField(TEXT("recording"), State->bStatRecording);
	StatFile->SetStringField(TEXT("file"), State->StatFile);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("mode"), State->Mode);
	Payload->SetObjectField(TEXT("sample"), Sample);
	Payload->SetObjectField(TEXT("csv"), Csv);
	Payload->SetObjectField(TEXT("stat_file"), StatFile);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleCaptureSeries(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<FString> AllowedFields = {
		TEXT("frame"),
		TEXT("offset_ms"),
		TEXT("frame_ms"),
		TEXT("game_ms"),
		TEXT("render_ms"),
		TEXT("rhi_ms"),
		TEXT("gpu_ms"),
	};
	FUnrealMCPJsonFieldSet Fields;
	FString FieldsError;
	if (!FUnrealMCPUtils::ParseJsonFieldSet(Params, TEXT("fields"), AllowedFields, Fields, FieldsError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FieldsError);
	}

	const int32 Total = State->FrameMs.Num();
	if (Total == 0 && !State->bRunning && !State->bHasResult)
	{
		return FUnrealMCPResult::Error(
			TEXT("CaptureNotRunning"),
			TEXT("No frame samples are available; run perf_capture_start first"));
	}
	int32 Offset = 0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("offset"), 0, 0, Total, Offset, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 Limit = 200;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 200, 1, 5000, Limit, ParamReadError1))
	{
		return ParamReadError1;
	}
	const int32 End = FMath::Min(Offset + Limit, Total);

	TArray<TSharedPtr<FJsonValue>> Samples;
	Samples.Reserve(End - Offset);
	for (int32 Index = Offset; Index < End; ++Index)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		if (Fields.Matches(TEXT("frame")))
		{
			Row->SetNumberField(TEXT("frame"), Index);
		}
		if (Fields.Matches(TEXT("offset_ms")))
		{
			Row->SetNumberField(TEXT("offset_ms"), State->Offsets[Index]);
		}
		if (Fields.Matches(TEXT("frame_ms")))
		{
			Row->SetNumberField(TEXT("frame_ms"), State->FrameMs[Index]);
		}
		if (Fields.Matches(TEXT("game_ms")))
		{
			Row->SetNumberField(TEXT("game_ms"), State->GameMs[Index]);
		}
		if (Fields.Matches(TEXT("render_ms")))
		{
			Row->SetNumberField(TEXT("render_ms"), State->RenderMs[Index]);
		}
		if (Fields.Matches(TEXT("rhi_ms")))
		{
			Row->SetNumberField(TEXT("rhi_ms"), State->RhiMs[Index]);
		}
		if (Fields.Matches(TEXT("gpu_ms")) && State->GpuMs.IsValidIndex(Index))
		{
			Row->SetNumberField(TEXT("gpu_ms"), State->GpuMs[Index]);
		}
		Samples.Add(MakeShared<FJsonValueObject>(Row));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("mode"), State->Mode);
	Payload->SetBoolField(TEXT("running"), State->bRunning);
	Payload->SetBoolField(TEXT("thread_times_available"), State->bThreadTimesAvailable);
	Payload->SetBoolField(TEXT("gpu_available"), State->bGpuAvailable);
	Payload->SetStringField(TEXT("stopped_reason"), State->StoppedReason);
	Payload->SetNumberField(TEXT("threshold_ms"), State->FrameThresholdMs);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Samples.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Total);
	Payload->SetArrayField(TEXT("samples"), Samples);
	if (State->bHasResult)
	{
		Payload->SetObjectField(
			TEXT("window"),
			_PerfHandler::TimeWindowJson(State->StartUtc, State->EndUtc, State->StartLocal, State->EndLocal));
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleCaptureStop(const TSharedPtr<FJsonObject>& Params)
{
	if (State->bRunning)
	{
		RemoveSamplingTicker();
		FinishCapture(TEXT("stop"));
	}
	if (!State->bHasResult)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureNotRunning"), TEXT("No frame capture was started"));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("mode"), State->Mode);
	Payload->SetBoolField(TEXT("pie_running"), State->bPieRunning);
	Payload->SetBoolField(TEXT("thread_times_available"), State->bThreadTimesAvailable);
	Payload->SetBoolField(TEXT("stat_unit_toggled"), State->bStatUnitStartedByCapture);
	Payload->SetBoolField(TEXT("stat_unit_restored"), State->bStatUnitRestored);
	Payload->SetStringField(TEXT("stopped_reason"), State->StoppedReason);
	Payload->SetNumberField(TEXT("frames"), State->FrameMs.Num());
	Payload->SetNumberField(
		TEXT("duration_ms"),
		FMath::Max(0.0, (State->StopSeconds - State->StartSeconds - State->WarmupSeconds) * 1000.0));
	Payload->SetObjectField(TEXT("frame"), _PerfHandler::StatsJson(State->FrameMs));
	if (State->bThreadTimesAvailable)
	{
		TSharedPtr<FJsonObject> Threads = MakeShared<FJsonObject>();
		Threads->SetObjectField(TEXT("game"), _PerfHandler::StatsJson(State->GameMs));
		Threads->SetObjectField(TEXT("render"), _PerfHandler::StatsJson(State->RenderMs));
		Threads->SetObjectField(TEXT("rhi"), _PerfHandler::StatsJson(State->RhiMs));
		Payload->SetObjectField(TEXT("threads"), Threads);
	}
	if (State->bIncludeGpu)
	{
		Payload->SetBoolField(TEXT("gpu_available"), State->bGpuAvailable);
		const FStatUnitData* UnitData =
			(GEngine && GEngine->GameViewport) ? GEngine->GameViewport->GetStatUnitData() : nullptr;
		if (UnitData)
		{
			Payload->SetNumberField(TEXT("unit_frame_ms"), UnitData->RawFrameTime);
		}
		if (State->bGpuAvailable)
		{
			Payload->SetObjectField(TEXT("gpu"), _PerfHandler::StatsJson(State->GpuMs));
		}
		else if (UnitData && UnitData->RawFrameTime > 0.0f)
		{
			Payload->SetStringField(
				TEXT("gpu_hint"),
				TEXT("stat unit data is updating but GPU frame cycles are 0; this RHI or build does not expose GPU timing."));
		}
		else
		{
			Payload->SetStringField(
				TEXT("gpu_hint"),
				TEXT("stat unit data did not update; GPU sampling needs an active game viewport (start PIE)."));
		}
	}

	double FrameSum = 0.0;
	for (const float Value : State->FrameMs)
	{
		FrameSum += Value;
	}
	Payload->SetNumberField(
		TEXT("fps_avg"),
		State->FrameMs.Num() > 0 && FrameSum > 0.0 ? 1000.0 * State->FrameMs.Num() / FrameSum : 0.0);
	Payload->SetNumberField(TEXT("hitches_total"), State->HitchesTotal);

	TArray<_PerfHandler::HitchSample> Hitches = State->Hitches;
	Hitches.Sort([](const _PerfHandler::HitchSample& A, const _PerfHandler::HitchSample& B)
	{
		return A.FrameMs > B.FrameMs;
	});
	if (Hitches.Num() > State->MaxHitches)
	{
		Hitches.SetNum(State->MaxHitches);
	}
	TArray<TSharedPtr<FJsonValue>> HitchJson;
	for (const _PerfHandler::HitchSample& Sample : Hitches)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("frame"), Sample.FrameIndex);
		Row->SetNumberField(TEXT("offset_ms"), Sample.OffsetMs);
		Row->SetNumberField(TEXT("frame_ms"), Sample.FrameMs);
		Row->SetNumberField(TEXT("game_ms"), Sample.GameMs);
		Row->SetNumberField(TEXT("render_ms"), Sample.RenderMs);
		Row->SetNumberField(TEXT("rhi_ms"), Sample.RhiMs);
		HitchJson.Add(MakeShared<FJsonValueObject>(Row));
	}
	Payload->SetArrayField(TEXT("hitches"), HitchJson);
	TArray<TSharedPtr<FJsonValue>> MarkerJson;
	for (const _PerfHandler::MarkerSample& Marker : State->Markers)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("name"), Marker.Name);
		Row->SetNumberField(TEXT("offset_ms"), Marker.OffsetMs);
		Row->SetNumberField(TEXT("frame"), Marker.Frame);
		MarkerJson.Add(MakeShared<FJsonValueObject>(Row));
	}
	Payload->SetArrayField(TEXT("markers"), MarkerJson);
	Payload->SetObjectField(
		TEXT("window"),
		_PerfHandler::TimeWindowJson(State->StartUtc, State->EndUtc, State->StartLocal, State->EndLocal));
	if (!State->bPieRunning)
	{
		Payload->SetStringField(TEXT("hint"), TEXT("The capture ran without PIE; these are editor idle-frame numbers."));
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleCsvStart(const TSharedPtr<FJsonObject>& Params)
{
#if CSV_PROFILER
	const FString Requested = FUnrealMCPUtils::GetStringParam(Params, TEXT("file"), FString());
	if (Requested.Contains(TEXT("/")) || Requested.Contains(TEXT("\\"))
		|| Requested.Contains(TEXT("..")) || Requested.Contains(TEXT(":")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("file must be a name without directories"));
	}
	if (Requested.EndsWith(TEXT(".gz")))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("Compressed CSV names are not supported; pass a .csv file name"));
	}
	if (FCsvProfiler::Get()->IsCapturing() || State->bCsvOwned)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureAlreadyRunning"), TEXT("A CSV capture is already running"));
	}

	const FString Folder = _PerfHandler::CsvFolder();
	IFileManager::Get().MakeDirectory(*Folder, true);
	FString FileName = Requested;
	if (FileName.IsEmpty())
	{
		FileName = FString::Printf(
			TEXT("UnrealMCP_%s.csv"),
			*FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S")));
	}
	else if (!FileName.EndsWith(TEXT(".csv")) && !FileName.EndsWith(TEXT(".csv.gz")))
	{
		FileName += TEXT(".csv");
	}
	State->CsvFile = FPaths::ConvertRelativePathToFull(Folder / FileName);
	State->bCsvOwned = true;
	FCsvProfiler::Get()->BeginCapture(-1, FString(), FileName);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("capturing"), true);
	// BeginCapture enqueues a command; IsCapturing only flips on a later frame.
	Payload->SetBoolField(TEXT("start_pending"), !FCsvProfiler::Get()->IsCapturing());
	Payload->SetStringField(TEXT("file"), State->CsvFile);
	Payload->SetStringField(TEXT("started_utc"), _PerfHandler::Iso(FDateTime::UtcNow()));
	return FUnrealMCPResult::Ok(Payload);
#else
	return FUnrealMCPResult::Error(
		TEXT("CsvProfilerUnavailable"),
		TEXT("This build does not include the CSV profiler"));
#endif
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleCsvStop(const TSharedPtr<FJsonObject>& Params)
{
#if CSV_PROFILER
	if (!State->bCsvOwned)
	{
		return FUnrealMCPResult::Error(
			TEXT("CaptureNotRunning"),
			TEXT("No CSV capture started by this tool is running"));
	}
	const bool bWasPendingStart = !FCsvProfiler::Get()->IsCapturing();
	// BeginCapture and EndCapture enqueue onto the same FIFO command queue, so a stop issued
	// before the queued start took effect still drains it instead of leaking the capture.
	State->CsvFuture = FCsvProfiler::Get()->EndCapture();
	State->bCsvOwned = false;

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("capturing"), false);
	Payload->SetBoolField(TEXT("writing"), true);
	Payload->SetStringField(TEXT("file"), State->CsvFile);
	Payload->SetBoolField(TEXT("was_pending_start"), bWasPendingStart);
	return FUnrealMCPResult::Ok(Payload);
#else
	return FUnrealMCPResult::Error(
		TEXT("CsvProfilerUnavailable"),
		TEXT("This build does not include the CSV profiler"));
#endif
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleStatStart(const TSharedPtr<FJsonObject>& Params)
{
	if (!GEngine)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("The engine is not available"));
	}
	if (State->bStatRecording)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureAlreadyRunning"), TEXT("A stat file capture is already running"));
	}
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("No editor world is active"));
	}

	FStringOutputDevice Output;
	const bool bHandled = GEngine->Exec(World, TEXT("stat startfile"), Output);
	if (!bHandled)
	{
		return FUnrealMCPResult::Error(
			TEXT("StatFileFailed"),
			FString::Printf(TEXT("stat startfile failed: %s"), *Output));
	}
	State->bStatRecording = true;
	State->StatStartUtc = FDateTime::UtcNow();
	State->StatFile.Reset();
	IFileManager::Get().MakeDirectory(*_PerfHandler::StatFolder(), true);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("recording"), true);
	Payload->SetStringField(
		TEXT("folder"),
		FPaths::ConvertRelativePathToFull(_PerfHandler::StatFolder()));
	Payload->SetStringField(TEXT("started_utc"), _PerfHandler::Iso(FDateTime::UtcNow()));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleStatStop(const TSharedPtr<FJsonObject>& Params)
{
	if (!State->bStatRecording)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureNotRunning"), TEXT("No stat file capture was started"));
	}
	if (!GEngine)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("The engine is not available"));
	}
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	FStringOutputDevice Output;
	const bool bHandled = World && GEngine->Exec(World, TEXT("stat stopfile"), Output);
	if (!bHandled)
	{
		return FUnrealMCPResult::Error(
			TEXT("StatFileFailed"),
			FString::Printf(TEXT("stat stopfile failed: %s"), *Output));
	}
	State->bStatRecording = false;

	const FString Folder = _PerfHandler::StatFolder();
	const FString InProgressSuffix = TEXT(".inprogress");
	FString NewestFile;
	FDateTime NewestStamp = FDateTime::MinValue();
	bool bWriting = false;
	if (IFileManager::Get().DirectoryExists(*Folder))
	{
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(
			Files,
			*Folder,
			TEXT("*.ue4stats"),
			true,
			false);
		IFileManager::Get().FindFilesRecursive(
			Files,
			*Folder,
			TEXT("*.inprogress"),
			true,
			false,
			false);
		for (const FString& FullPath : Files)
		{
			FDateTime Stamp = IFileManager::Get().GetTimeStamp(*FullPath);
			if (Stamp == FDateTime::MinValue())
			{
				// The writer can rename .inprogress between enumeration and stat; treat it as new.
				Stamp = State->StatStartUtc;
			}
			if (Stamp + FTimespan::FromSeconds(1.0) < State->StatStartUtc)
			{
				continue;
			}
			if (Stamp <= NewestStamp)
			{
				continue;
			}
			NewestStamp = Stamp;
			bWriting = FullPath.EndsWith(InProgressSuffix);
			NewestFile = bWriting
				? FullPath.LeftChop(InProgressSuffix.Len())
				: FullPath;
		}
	}
	if (!NewestFile.IsEmpty())
	{
		State->StatFile = FPaths::ConvertRelativePathToFull(NewestFile);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetBoolField(TEXT("recording"), false);
	Payload->SetBoolField(TEXT("writing"), bWriting);
	if (NewestFile.IsEmpty())
	{
		Payload->SetStringField(TEXT("hint"), TEXT("No .ue4stats file appeared; the engine may not have written a capture."));
	}
	else
	{
		Payload->SetStringField(TEXT("file"), State->StatFile);
		Payload->SetNumberField(TEXT("bytes"), static_cast<double>(IFileManager::Get().FileSize(*NewestFile)));
		Payload->SetStringField(
			TEXT("hint"),
			bWriting
				? TEXT("The engine is still writing the .ue4stats file; open the final path in the editor Profiler once writing is false.")
				: TEXT("Open this file in the editor Profiler; UnrealMCP does not parse .ue4stats."));
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleStatGroup(const TSharedPtr<FJsonObject>& Params)
{
	if (!GEngine)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("The engine is not available"));
	}
	FString Group = FUnrealMCPUtils::GetStringParam(Params, TEXT("group"), FString());
	Group.TrimStartAndEndInline();
	if (Group.IsEmpty() || Group.Len() > 64)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("group must be 1-64 characters"));
	}
	for (const TCHAR Ch : Group)
	{
		if (!FChar::IsAlnum(Ch) && Ch != TCHAR('_'))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("group may only contain letters, digits, and underscores"));
		}
	}
	const bool bRequested = FUnrealMCPUtils::GetBoolParam(Params, TEXT("enabled"), true);

	bool bPieRunning = false;
	UWorld* World = nullptr;
	const FString Mode = _PerfHandler::ResolveMode(bPieRunning, World);
	FViewportClient* StatClient = _PerfHandler::StatViewportClient();
	if (!StatClient)
	{
		return FUnrealMCPResult::Error(TEXT("NoViewport"), TEXT("No viewport is available for stat groups"));
	}

	const bool bCurrent = StatClient->IsStatEnabled(Group);
	const bool bRestorePrevious = FUnrealMCPUtils::GetBoolParam(Params, TEXT("restore_previous"), true);
	UWorld* ExecWorld = World
		? World
		: (GEditor ? GEditor->GetEditorWorldContext().World() : nullptr);
	auto ExecStat = [&](FString& OutError) -> bool
	{
		if (!ExecWorld)
		{
			OutError = TEXT("No world is available for the stat command");
			return false;
		}
		FStringOutputDevice Output;
		const FString Command = FString::Printf(TEXT("stat %s"), *Group);
		FCommonViewportClient* PreviousClient = GStatProcessingViewportClient;
		GStatProcessingViewportClient = static_cast<FCommonViewportClient*>(StatClient);
		const bool bHandled = GEngine->Exec(ExecWorld, *Command, Output);
		GStatProcessingViewportClient = PreviousClient;
		if (!bHandled)
		{
			OutError = FString::Printf(TEXT("stat command was not handled: %s"), *Output);
			return false;
		}
		return true;
	};

	bool bChanged = false;
	FString RestoreError;
	if (bCurrent != bRequested)
	{
		FString ExecError;
		if (!ExecStat(ExecError))
		{
			return FUnrealMCPResult::Error(
				ExecWorld ? TEXT("CommandNotFound") : TEXT("NoEditor"), ExecError);
		}
		bChanged = true;
		if (bRestorePrevious && StatClient->IsStatEnabled(Group) != bCurrent)
		{
			FString RestoreExecError;
			if (!ExecStat(RestoreExecError))
			{
				RestoreError = RestoreExecError;
			}
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("group"), Group);
	Payload->SetStringField(TEXT("mode"), Mode);
	Payload->SetBoolField(TEXT("pie_running"), bPieRunning);
	Payload->SetBoolField(TEXT("requested"), bRequested);
	Payload->SetBoolField(TEXT("enabled"), StatClient->IsStatEnabled(Group));
	Payload->SetBoolField(TEXT("changed"), bChanged);
	Payload->SetBoolField(TEXT("previous_enabled"), bCurrent);
	Payload->SetBoolField(TEXT("restore_previous"), bRestorePrevious);
	Payload->SetBoolField(
		TEXT("restored"), bRestorePrevious && StatClient->IsStatEnabled(Group) == bCurrent);
	if (!RestoreError.IsEmpty())
	{
		Payload->SetStringField(TEXT("restore_error"), RestoreError);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleWorldStats(const TSharedPtr<FJsonObject>& Params)
{
	bool bPieRunning = false;
	UWorld* World = nullptr;
	const FString Mode = _PerfHandler::ResolveMode(bPieRunning, World);
	if (!World)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("No world is available"));
	}
	const FString ClassFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_filter"), FString());
	const FString LevelFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("level_filter"), FString());
	const bool bIncludeComponents = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_components"), false);
	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 200, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 LevelOffset = 0;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("level_offset"), 0, 0, MAX_int32, LevelOffset, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 LevelLimit = 0;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("level_limit"), 0, 0, 500, LevelLimit, ParamReadError1))
	{
		return ParamReadError1;
	}
	int32 MaxActors = 200000;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_actors"), 200000, 1, 1000000, MaxActors, ParamReadError2))
	{
		return ParamReadError2;
	}
	const bool bRefresh = FUnrealMCPUtils::GetBoolParam(Params, TEXT("refresh"), false);
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError3;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 60.0, MaxSeconds, ParamReadError3))
	{
		return ParamReadError3;
	}

	const double StartSeconds = FPlatformTime::Seconds();
	TMap<FString, _PerfHandler::ClassStats> Classes;
	TMap<FString, _PerfHandler::ClassStats> LevelStats;
	int32 ActorsTotal = 0;
	int32 ActorsMatched = 0;
	int32 TickingMatched = 0;
	int32 ComponentsTotal = 0;
	int32 TickingComponentsTotal = 0;
	FString StoppedReason;
	const FString Signature = FString::Printf(
		TEXT("%s|%s|%s|%d|%d|%.2f"),
		*World->GetName(),
		*ClassFilter,
		*LevelFilter,
		bIncludeComponents ? 1 : 0,
		MaxActors,
		MaxSeconds);
	const bool bCacheHit = !bRefresh
		&& State->WorldStatsCacheValue.bValid
		&& State->WorldStatsCacheValue.Signature == Signature
		&& StartSeconds - State->WorldStatsCacheValue.CapturedAt <= 5.0;
	if (bCacheHit)
	{
		Classes = State->WorldStatsCacheValue.Classes;
		LevelStats = State->WorldStatsCacheValue.LevelStats;
		ActorsTotal = State->WorldStatsCacheValue.ActorsTotal;
		ActorsMatched = State->WorldStatsCacheValue.ActorsMatched;
		TickingMatched = State->WorldStatsCacheValue.TickingMatched;
		ComponentsTotal = State->WorldStatsCacheValue.ComponentsTotal;
		TickingComponentsTotal = State->WorldStatsCacheValue.TickingComponentsTotal;
		StoppedReason = State->WorldStatsCacheValue.StoppedReason;
	}
	else
	{
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		if (ActorsTotal >= MaxActors)
		{
			StoppedReason = TEXT("actors");
			break;
		}
		if ((ActorsTotal & 255) == 0 && FPlatformTime::Seconds() - StartSeconds > MaxSeconds)
		{
			StoppedReason = TEXT("time");
			break;
		}
		AActor* Actor = *It;
		if (!IsValid(Actor))
		{
			continue;
		}
		ActorsTotal++;
		const FString ClassName = Actor->GetClass()->GetName();
		const FString LevelName =
			(Actor->GetLevel() && Actor->GetLevel()->GetOutermost())
				? Actor->GetLevel()->GetOutermost()->GetName()
				: FString();
		if (!ClassFilter.IsEmpty() && !ClassName.Contains(ClassFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		if (!LevelFilter.IsEmpty() && !LevelName.Contains(LevelFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		ActorsMatched++;
		_PerfHandler::ClassStats& LevelEntry = LevelStats.FindOrAdd(LevelName);
		LevelEntry.Actors++;
		const bool bTicking = Actor->PrimaryActorTick.bCanEverTick && Actor->IsActorTickEnabled();
		_PerfHandler::ClassStats& Stats = Classes.FindOrAdd(ClassName);
		Stats.Actors++;
		if (bTicking)
		{
			Stats.Ticking++;
			LevelEntry.Ticking++;
			TickingMatched++;
		}
		if (bIncludeComponents)
		{
			const TSet<UActorComponent*>& Components = Actor->GetComponents();
			int32 TickingComponents = 0;
			for (UActorComponent* Component : Components)
			{
				if (Component && Component->IsComponentTickEnabled())
				{
					TickingComponents++;
				}
			}
			Stats.Components += Components.Num();
			Stats.TickingComponents += TickingComponents;
			LevelEntry.Components += Components.Num();
			LevelEntry.TickingComponents += TickingComponents;
			ComponentsTotal += Components.Num();
			TickingComponentsTotal += TickingComponents;
		}
	}

		State->WorldStatsCacheValue.bValid = true;
		State->WorldStatsCacheValue.Signature = Signature;
		State->WorldStatsCacheValue.CapturedAt = StartSeconds;
		State->WorldStatsCacheValue.StoppedReason = StoppedReason;
		State->WorldStatsCacheValue.ActorsTotal = ActorsTotal;
		State->WorldStatsCacheValue.ActorsMatched = ActorsMatched;
		State->WorldStatsCacheValue.TickingMatched = TickingMatched;
		State->WorldStatsCacheValue.ComponentsTotal = ComponentsTotal;
		State->WorldStatsCacheValue.TickingComponentsTotal = TickingComponentsTotal;
		State->WorldStatsCacheValue.Classes = Classes;
		State->WorldStatsCacheValue.LevelStats = LevelStats;
	}

	TArray<TPair<FString, _PerfHandler::ClassStats>> ClassRows;
	ClassRows.Reserve(Classes.Num());
	for (const TPair<FString, _PerfHandler::ClassStats>& Pair : Classes)
	{
		ClassRows.Add(Pair);
	}
	ClassRows.Sort([](const TPair<FString, _PerfHandler::ClassStats>& A, const TPair<FString, _PerfHandler::ClassStats>& B)
	{
		if (A.Value.Actors != B.Value.Actors)
		{
			return A.Value.Actors > B.Value.Actors;
		}
		return A.Key < B.Key;
	});
	const int32 TotalClasses = ClassRows.Num();
	const int32 PageStart = FMath::Min(Offset, TotalClasses);
	const int32 PageEnd = FMath::Min(PageStart + Limit, TotalClasses);

	TArray<TSharedPtr<FJsonValue>> Rows;
	for (int32 Index = PageStart; Index < PageEnd; ++Index)
	{
		const TPair<FString, _PerfHandler::ClassStats>& Pair = ClassRows[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("class"), Pair.Key);
		Row->SetNumberField(TEXT("actors"), Pair.Value.Actors);
		Row->SetNumberField(TEXT("ticking"), Pair.Value.Ticking);
		if (bIncludeComponents)
		{
			Row->SetNumberField(TEXT("components"), Pair.Value.Components);
			Row->SetNumberField(TEXT("ticking_components"), Pair.Value.TickingComponents);
		}
		Rows.Add(MakeShared<FJsonValueObject>(Row));
	}

	TArray<TSharedPtr<FJsonValue>> Levels;
	const TArray<ULevel*>& WorldLevels = World->GetLevels();
	bool bLevelsTruncated = false;
	for (ULevel* Level : WorldLevels)
	{
		if (!Level)
		{
			continue;
		}
		if (Levels.Num() >= 200)
		{
			bLevelsTruncated = true;
			break;
		}
		Levels.Add(MakeShared<FJsonValueString>(
			Level->GetOutermost() ? Level->GetOutermost()->GetName() : FString()));
	}

	TArray<TPair<FString, _PerfHandler::ClassStats>> LevelRows;
	LevelRows.Reserve(LevelStats.Num());
	for (const TPair<FString, _PerfHandler::ClassStats>& Pair : LevelStats)
	{
		LevelRows.Add(Pair);
	}
	LevelRows.Sort([](const TPair<FString, _PerfHandler::ClassStats>& A, const TPair<FString, _PerfHandler::ClassStats>& B)
	{
		if (A.Value.Actors != B.Value.Actors)
		{
			return A.Value.Actors > B.Value.Actors;
		}
		return A.Key < B.Key;
	});
	TArray<TSharedPtr<FJsonValue>> LevelJsonRows;
	const int32 LevelStart = FMath::Min(LevelOffset, LevelRows.Num());
	const int32 LevelEnd = LevelLimit > 0
		? FMath::Min(LevelStart + LevelLimit, LevelRows.Num())
		: LevelRows.Num();
	for (int32 Index = LevelStart; Index < LevelEnd; ++Index)
	{
		const TPair<FString, _PerfHandler::ClassStats>& Pair = LevelRows[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("package"), Pair.Key);
		Row->SetNumberField(TEXT("actors"), Pair.Value.Actors);
		Row->SetNumberField(TEXT("ticking"), Pair.Value.Ticking);
		if (bIncludeComponents)
		{
			Row->SetNumberField(TEXT("components"), Pair.Value.Components);
			Row->SetNumberField(TEXT("ticking_components"), Pair.Value.TickingComponents);
		}
		LevelJsonRows.Add(MakeShared<FJsonValueObject>(Row));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("mode"), Mode);
	Payload->SetBoolField(TEXT("pie_running"), bPieRunning);
	Payload->SetBoolField(TEXT("snapshot_cached"), bCacheHit);
	Payload->SetNumberField(
		TEXT("snapshot_age_ms"),
		bCacheHit ? (StartSeconds - State->WorldStatsCacheValue.CapturedAt) * 1000.0 : 0.0);
	TSharedPtr<FJsonObject> WorldJson = MakeShared<FJsonObject>();
	WorldJson->SetStringField(TEXT("name"), World->GetName());
	WorldJson->SetStringField(
		TEXT("map"),
		World->GetOutermost() ? World->GetOutermost()->GetName() : FString());
	Payload->SetObjectField(TEXT("world"), WorldJson);
	Payload->SetStringField(TEXT("class_filter"), ClassFilter);
	Payload->SetStringField(TEXT("level_filter"), LevelFilter);
	Payload->SetBoolField(TEXT("include_components"), bIncludeComponents);
	Payload->SetNumberField(TEXT("actors_total"), ActorsTotal);
	Payload->SetNumberField(TEXT("actors_matched"), ActorsMatched);
	Payload->SetNumberField(TEXT("ticking_actors"), TickingMatched);
	if (bIncludeComponents)
	{
		Payload->SetNumberField(TEXT("components_total"), ComponentsTotal);
		Payload->SetNumberField(TEXT("ticking_components"), TickingComponentsTotal);
	}
	Payload->SetArrayField(TEXT("loaded_levels"), Levels);
	Payload->SetNumberField(TEXT("levels_total"), WorldLevels.Num());
	Payload->SetBoolField(TEXT("loaded_levels_truncated"), bLevelsTruncated);
	Payload->SetNumberField(TEXT("level_stats_total"), LevelRows.Num());
	Payload->SetNumberField(TEXT("level_stats_offset"), LevelStart);
	Payload->SetNumberField(TEXT("level_stats_limit"), LevelLimit);
	Payload->SetNumberField(TEXT("level_stats_count"), LevelJsonRows.Num());
	Payload->SetBoolField(TEXT("level_stats_truncated"), LevelEnd < LevelRows.Num());
	Payload->SetArrayField(TEXT("level_stats"), LevelJsonRows);
	Payload->SetNumberField(TEXT("class_total"), TotalClasses);
	Payload->SetNumberField(TEXT("offset"), PageStart);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Rows.Num());
	Payload->SetBoolField(TEXT("truncated"), PageEnd < TotalClasses);
	Payload->SetArrayField(TEXT("classes"), Rows);
	Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	Payload->SetBoolField(TEXT("scan_truncated"), !StoppedReason.IsEmpty());
	Payload->SetBoolField(TEXT("total_exact"), StoppedReason.IsEmpty());
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleAssetMemory(const TSharedPtr<FJsonObject>& Params)
{
	bool bPieRunning = false;
	UWorld* World = nullptr;
	const FString Mode = _PerfHandler::ResolveMode(bPieRunning, World);
	const FString ClassFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("class_filter"), FString());
	int32 Offset = 0;
	int32 Limit = 20;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 20, 200, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 TopN = 20;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("top_n"), 20, 1, 100, TopN, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 MaxAssets = 50000;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_assets"), 50000, 1, 500000, MaxAssets, ParamReadError1))
	{
		return ParamReadError1;
	}
	double MaxSeconds = 15.0;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 15.0, 0.1, 120.0, MaxSeconds, ParamReadError2))
	{
		return ParamReadError2;
	}

	IAssetRegistry& Registry =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	const double StartSeconds = FPlatformTime::Seconds();
	int32 Scanned = 0;
	int32 Matched = 0;
	int32 WithSize = 0;
	int64 TotalBytes = 0;
	int64 TotalDiskBytes = 0;
	FString StoppedReason;
	TArray<_PerfHandler::AssetRow> Assets;
	TMap<FString, _PerfHandler::AssetClassStats> Classes;
	TMap<FString, _PerfHandler::AssetClassStats> Directories;
	const FString Signature =
		FString::Printf(TEXT("%s|%d|%.2f"), *ClassFilter, MaxAssets, MaxSeconds);
	bool bSnapshotCached = false;
	double SnapshotAgeMs = 0.0;
	if (State->AssetMemoryCacheValue.bValid
		&& State->AssetMemoryCacheValue.Signature == Signature
		&& StartSeconds - State->AssetMemoryCacheValue.CapturedAt <= 5.0
		&& !FUnrealMCPUtils::GetBoolParam(Params, TEXT("refresh"), false))
	{
		_PerfHandler::AssetMemoryCache& Cache = State->AssetMemoryCacheValue;
		StoppedReason = Cache.StoppedReason;
		Scanned = Cache.Scanned;
		Matched = Cache.Matched;
		WithSize = Cache.WithSize;
		TotalBytes = Cache.TotalBytes;
		TotalDiskBytes = Cache.TotalDiskBytes;
		Assets = Cache.Assets;
		Classes = Cache.Classes;
		Directories = Cache.Directories;
		SnapshotAgeMs = (StartSeconds - Cache.CapturedAt) * 1000.0;
		bSnapshotCached = true;
	}
	if (!bSnapshotCached)
	{
	for (TObjectIterator<UObject> It; It; ++It)
	{
		UObject* Object = *It;
		if (!IsValid(Object) || !Object->IsAsset())
		{
			continue;
		}
		if (Scanned >= MaxAssets)
		{
			StoppedReason = TEXT("assets");
			break;
		}
		if ((Scanned & 255) == 0 && FPlatformTime::Seconds() - StartSeconds > MaxSeconds)
		{
			StoppedReason = TEXT("time");
			break;
		}
		if ((Scanned & 255) == 0 && FUnrealMCPUtils::ConsumeCancelRequest())
		{
			StoppedReason = TEXT("cancelled");
			break;
		}
		Scanned++;
		const FString ClassName = Object->GetClass()->GetName();
		if (!ClassFilter.IsEmpty() && !ClassName.Contains(ClassFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		Matched++;
		FResourceSizeEx Size(EResourceSizeMode::Type::Exclusive);
		Object->GetResourceSizeEx(Size);
		const int64 Bytes = Size.GetTotalMemoryBytes();
		const FName PackageName =
			Object->GetOutermost() ? Object->GetOutermost()->GetFName() : NAME_None;
		const FAssetPackageData* PackageData = Registry.GetAssetPackageData(PackageName);
		const int64 DiskBytes = PackageData ? PackageData->DiskSize : 0;
		TotalBytes += Bytes;
		TotalDiskBytes += DiskBytes;
		_PerfHandler::AssetClassStats& ClassStat = Classes.FindOrAdd(ClassName);
		ClassStat.Count++;
		ClassStat.Bytes += Bytes;
		ClassStat.DiskBytes += DiskBytes;
		_PerfHandler::AssetClassStats& DirectoryStats = Directories.FindOrAdd(
			_PerfHandler::AssetDirectory(Object->GetOutermost() ? Object->GetOutermost()->GetName() : FString()));
		DirectoryStats.Count++;
		DirectoryStats.Bytes += Bytes;
		DirectoryStats.DiskBytes += DiskBytes;
		if (Bytes > 0)
		{
			WithSize++;
			_PerfHandler::AssetRow& Row = Assets.AddDefaulted_GetRef();
			Row.Path = Object->GetPathName();
			Row.ClassName = ClassName;
			Row.Bytes = Bytes;
			Row.DiskBytes = DiskBytes;
		}
	}
	Assets.Sort([](const _PerfHandler::AssetRow& A, const _PerfHandler::AssetRow& B)
	{
		if (A.Bytes != B.Bytes)
		{
			return A.Bytes > B.Bytes;
		}
		return A.Path < B.Path;
	});
	_PerfHandler::AssetMemoryCache& Cache = State->AssetMemoryCacheValue;
	Cache.bValid = true;
	Cache.Signature = Signature;
	Cache.CapturedAt = FPlatformTime::Seconds();
	Cache.StoppedReason = StoppedReason;
	Cache.Scanned = Scanned;
	Cache.Matched = Matched;
	Cache.WithSize = WithSize;
	Cache.TotalBytes = TotalBytes;
	Cache.TotalDiskBytes = TotalDiskBytes;
	Cache.Assets = Assets;
	Cache.Classes = Classes;
	Cache.Directories = Directories;
	}
	const int32 TotalAssets = Assets.Num();
	const int32 PageStart = FMath::Min(Offset, TotalAssets);
	const int32 PageEnd = FMath::Min(PageStart + Limit, TotalAssets);

	TArray<TSharedPtr<FJsonValue>> AssetRows;
	for (int32 Index = PageStart; Index < PageEnd; ++Index)
	{
		const _PerfHandler::AssetRow& Asset = Assets[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("path"), Asset.Path);
		Row->SetStringField(TEXT("class"), Asset.ClassName);
		Row->SetNumberField(TEXT("bytes"), static_cast<double>(Asset.Bytes));
		Row->SetNumberField(TEXT("mb"), static_cast<double>(Asset.Bytes) / (1024.0 * 1024.0));
		Row->SetNumberField(TEXT("disk_bytes"), static_cast<double>(Asset.DiskBytes));
		Row->SetNumberField(TEXT("disk_mb"), static_cast<double>(Asset.DiskBytes) / (1024.0 * 1024.0));
		AssetRows.Add(MakeShared<FJsonValueObject>(Row));
	}

	TArray<TPair<FString, _PerfHandler::AssetClassStats>> ClassRows;
	ClassRows.Reserve(Classes.Num());
	for (const TPair<FString, _PerfHandler::AssetClassStats>& Pair : Classes)
	{
		ClassRows.Add(Pair);
	}
	ClassRows.Sort([](const TPair<FString, _PerfHandler::AssetClassStats>& A, const TPair<FString, _PerfHandler::AssetClassStats>& B)
	{
		if (A.Value.Bytes != B.Value.Bytes)
		{
			return A.Value.Bytes > B.Value.Bytes;
		}
		return A.Key < B.Key;
	});
	TArray<TSharedPtr<FJsonValue>> ClassJson;
	for (int32 Index = 0; Index < FMath::Min(ClassRows.Num(), TopN); ++Index)
	{
		const TPair<FString, _PerfHandler::AssetClassStats>& Pair = ClassRows[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("class"), Pair.Key);
		Row->SetNumberField(TEXT("count"), Pair.Value.Count);
		Row->SetNumberField(TEXT("bytes"), static_cast<double>(Pair.Value.Bytes));
		Row->SetNumberField(TEXT("mb"), static_cast<double>(Pair.Value.Bytes) / (1024.0 * 1024.0));
		Row->SetNumberField(TEXT("disk_bytes"), static_cast<double>(Pair.Value.DiskBytes));
		Row->SetNumberField(TEXT("disk_mb"), static_cast<double>(Pair.Value.DiskBytes) / (1024.0 * 1024.0));
		ClassJson.Add(MakeShared<FJsonValueObject>(Row));
	}

	TArray<TPair<FString, _PerfHandler::AssetClassStats>> DirectoryRows;
	DirectoryRows.Reserve(Directories.Num());
	for (const TPair<FString, _PerfHandler::AssetClassStats>& Pair : Directories)
	{
		DirectoryRows.Add(Pair);
	}
	DirectoryRows.Sort([](const TPair<FString, _PerfHandler::AssetClassStats>& A, const TPair<FString, _PerfHandler::AssetClassStats>& B)
	{
		if (A.Value.Bytes != B.Value.Bytes)
		{
			return A.Value.Bytes > B.Value.Bytes;
		}
		return A.Key < B.Key;
	});
	TArray<TSharedPtr<FJsonValue>> DirectoryJson;
	for (int32 Index = 0; Index < FMath::Min(DirectoryRows.Num(), TopN); ++Index)
	{
		const TPair<FString, _PerfHandler::AssetClassStats>& Pair = DirectoryRows[Index];
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("path"), Pair.Key);
		Row->SetNumberField(TEXT("count"), Pair.Value.Count);
		Row->SetNumberField(TEXT("bytes"), static_cast<double>(Pair.Value.Bytes));
		Row->SetNumberField(TEXT("mb"), static_cast<double>(Pair.Value.Bytes) / (1024.0 * 1024.0));
		Row->SetNumberField(TEXT("disk_bytes"), static_cast<double>(Pair.Value.DiskBytes));
		Row->SetNumberField(TEXT("disk_mb"), static_cast<double>(Pair.Value.DiskBytes) / (1024.0 * 1024.0));
		DirectoryJson.Add(MakeShared<FJsonValueObject>(Row));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("mode"), Mode);
	Payload->SetBoolField(TEXT("pie_running"), bPieRunning);
	Payload->SetStringField(TEXT("class_filter"), ClassFilter);
	Payload->SetBoolField(TEXT("snapshot_cached"), bSnapshotCached);
	Payload->SetNumberField(TEXT("snapshot_age_ms"), SnapshotAgeMs);
	Payload->SetNumberField(TEXT("assets_scanned"), Scanned);
	Payload->SetNumberField(TEXT("assets_matched"), Matched);
	Payload->SetNumberField(TEXT("assets_with_size"), WithSize);
	Payload->SetNumberField(TEXT("total_bytes"), static_cast<double>(TotalBytes));
	Payload->SetNumberField(TEXT("total_mb"), static_cast<double>(TotalBytes) / (1024.0 * 1024.0));
	Payload->SetNumberField(TEXT("total_disk_bytes"), static_cast<double>(TotalDiskBytes));
	Payload->SetNumberField(TEXT("total_disk_mb"), static_cast<double>(TotalDiskBytes) / (1024.0 * 1024.0));
	Payload->SetNumberField(TEXT("total"), TotalAssets);
	Payload->SetNumberField(TEXT("offset"), PageStart);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), AssetRows.Num());
	Payload->SetBoolField(TEXT("truncated"), PageEnd < TotalAssets);
	Payload->SetArrayField(TEXT("assets"), AssetRows);
	Payload->SetNumberField(TEXT("class_total"), ClassRows.Num());
	Payload->SetNumberField(TEXT("top_n"), TopN);
	Payload->SetArrayField(TEXT("classes"), ClassJson);
	Payload->SetNumberField(TEXT("directory_total"), DirectoryRows.Num());
	Payload->SetArrayField(TEXT("directories"), DirectoryJson);
	Payload->SetStringField(TEXT("stopped_reason"), StoppedReason);
	Payload->SetBoolField(TEXT("scan_truncated"), !StoppedReason.IsEmpty());
	Payload->SetBoolField(TEXT("total_exact"), StoppedReason.IsEmpty());
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleMarker(const TSharedPtr<FJsonObject>& Params)
{
	if (!GEngine)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("The engine is not available"));
	}
	FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"), FString());
	Name.TrimStartAndEndInline();
	if (Name.IsEmpty() || Name.Len() > 64)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("name must be 1-64 characters"));
	}
	for (const TCHAR Ch : Name)
	{
		if (!FChar::IsAlnum(Ch) && Ch != TCHAR('_'))
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"),
				TEXT("name may only contain letters, digits, and underscores"));
		}
	}
	bool bPieRunning = false;
	UWorld* World = nullptr;
	const FString Mode = _PerfHandler::ResolveMode(bPieRunning, World);
	UWorld* ExecWorld = World
		? World
		: (GEditor ? GEditor->GetEditorWorldContext().World() : nullptr);
	if (!ExecWorld)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("No world is available for the marker"));
	}
	const FString Command = FString::Printf(TEXT("stat namedmarker %s"), *Name);
	FStringOutputDevice Output;
	const bool bHandled = GEngine->Exec(ExecWorld, *Command, Output);
	if (!bHandled)
	{
		return FUnrealMCPResult::Error(
			TEXT("CommandNotFound"),
			FString::Printf(TEXT("stat namedmarker was not handled: %s"), *Output));
	}

	bool bCsvMetadata = false;
#if CSV_PROFILER
	if (FCsvProfiler::Get()->IsCapturing())
	{
		const FString Key = FString::Printf(
			TEXT("UnrealMCPMarker_%s"),
			*FDateTime::Now().ToString(TEXT("%H%M%S")));
		FCsvProfiler::SetMetadata(*Key, *Name);
		bCsvMetadata = true;
	}
#endif

	float MarkerOffsetMs = 0.0f;
	int32 MarkerFrame = 0;
	bool bRecordedInCapture = false;
	if (State->bRunning && State->Markers.Num() < 200)
	{
		const double Now = FPlatformTime::Seconds();
		MarkerOffsetMs = static_cast<float>(
			FMath::Max(0.0, (Now - State->StartSeconds - State->WarmupSeconds) * 1000.0));
		MarkerFrame = State->FrameMs.Num();
		_PerfHandler::MarkerSample& Sample = State->Markers.AddDefaulted_GetRef();
		Sample.Name = Name;
		Sample.OffsetMs = MarkerOffsetMs;
		Sample.Frame = MarkerFrame;
		bRecordedInCapture = true;
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Name);
	Payload->SetStringField(TEXT("command"), Command);
	Payload->SetStringField(TEXT("mode"), Mode);
	Payload->SetBoolField(TEXT("pie_running"), bPieRunning);
	Payload->SetBoolField(TEXT("handled"), true);
	Payload->SetBoolField(TEXT("csv_metadata"), bCsvMetadata);
	Payload->SetBoolField(TEXT("recorded_in_capture"), bRecordedInCapture);
	if (bRecordedInCapture)
	{
		Payload->SetNumberField(TEXT("offset_ms"), MarkerOffsetMs);
		Payload->SetNumberField(TEXT("frame"), MarkerFrame);
	}
	Payload->SetStringField(
		TEXT("hint"),
		bCsvMetadata
			? TEXT("The marker is in the active CSV metadata and in the stats stream.")
			: TEXT("The marker is in the stats stream; CSV markers are file metadata, so start a CSV capture to record one."));
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleLevelMemory(const TSharedPtr<FJsonObject>& Params)
{
	bool bPieRunning = false;
	UWorld* World = nullptr;
	const FString Mode = _PerfHandler::ResolveMode(bPieRunning, World);
	if (!World)
	{
		return FUnrealMCPResult::Error(TEXT("NoEditor"), TEXT("No world is available"));
	}
	int32 MaxDepth = 1;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_depth"), 1, 1, 3, MaxDepth, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 MaxDependencies = 5000;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_dependencies"), 5000, 1, 50000, MaxDependencies, ParamReadError1))
	{
		return ParamReadError1;
	}
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 60.0, MaxSeconds, ParamReadError2))
	{
		return ParamReadError2;
	}
	int32 MaxObjects = 200000;
	FUnrealMCPResult ParamReadError3;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_objects"), 200000, 1, 2000000, MaxObjects, ParamReadError3))
	{
		return ParamReadError3;
	}
	const double StartSeconds = FPlatformTime::Seconds();
	double MaxScanSeconds = 3.0;
	FUnrealMCPResult ParamReadError4;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_scan_seconds"), 3.0, 0.1, MaxSeconds, MaxScanSeconds, ParamReadError4))
	{
		return ParamReadError4;
	}
	const double ScanDeadline = StartSeconds + MaxScanSeconds;

	IAssetRegistry& Registry =
		FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	const TArray<ULevel*>& WorldLevels = World->GetLevels();

	struct FPerfLevelDeps
	{
		FString PackageName;
		TSet<FName> Visited;
		bool bTruncated = false;
		FString StopReason;
	};
	TArray<FPerfLevelDeps> LevelDeps;
	TSet<FName> NeededPackages;
	bool bScanTimeExceeded = false;
	bool bAnyTruncated = false;
	int32 LevelsScanned = 0;
	for (int32 LevelIndex = 0; LevelIndex < WorldLevels.Num() && LevelIndex < 200; ++LevelIndex)
	{
		ULevel* Level = WorldLevels[LevelIndex];
		if (!Level || !Level->GetOutermost())
		{
			continue;
		}
		FPerfLevelDeps Deps;
		Deps.PackageName = Level->GetOutermost()->GetName();
		TArray<TPair<FName, int32>> Queue;
		Queue.Add(TPair<FName, int32>(FName(*Deps.PackageName), 0));
		int32 Head = 0;
		while (Head < Queue.Num())
		{
			if (bScanTimeExceeded || FPlatformTime::Seconds() > ScanDeadline)
			{
				bScanTimeExceeded = true;
				Deps.StopReason = TEXT("time");
				break;
			}
			if (Deps.Visited.Num() >= MaxDependencies)
			{
				Deps.bTruncated = true;
				Deps.StopReason = TEXT("dependencies");
				break;
			}
			const TPair<FName, int32> Current = Queue[Head++];
			if (Deps.Visited.Contains(Current.Key))
			{
				continue;
			}
			Deps.Visited.Add(Current.Key);
			NeededPackages.Add(Current.Key);
			if (Current.Value >= MaxDepth)
			{
				continue;
			}
			TArray<FAssetDependency> Dependencies;
			Registry.GetDependencies(
				FAssetIdentifier(Current.Key),
				Dependencies,
				UE::AssetRegistry::EDependencyCategory::Package,
				UE::AssetRegistry::FDependencyQuery());
			for (const FAssetDependency& Dependency : Dependencies)
			{
				const FName DependencyName = Dependency.AssetId.PackageName;
				if (!DependencyName.IsNone() && !Deps.Visited.Contains(DependencyName))
				{
					Queue.Add(TPair<FName, int32>(DependencyName, Current.Value + 1));
				}
			}
		}
		++LevelsScanned;
		bAnyTruncated |= Deps.bTruncated;
		LevelDeps.Add(MoveTemp(Deps));
	}

	TMap<FName, int64> AssetBytes;
	int32 ScannedObjects = 0;
	FString ObjectStop;
	for (TObjectIterator<UObject> It; It; ++It)
	{
		if (ScannedObjects >= MaxObjects)
		{
			ObjectStop = TEXT("objects");
			break;
		}
		if (FPlatformTime::Seconds() - StartSeconds > MaxSeconds)
		{
			ObjectStop = TEXT("time");
			break;
		}
		if ((ScannedObjects & 255) == 0 && FUnrealMCPUtils::ConsumeCancelRequest())
		{
			ObjectStop = TEXT("cancelled");
			break;
		}
		++ScannedObjects;
		UObject* Object = *It;
		if (!IsValid(Object) || !Object->IsAsset())
		{
			continue;
		}
		UObject* Outer = Object->GetOutermost();
		if (!Outer || !NeededPackages.Contains(Outer->GetFName()))
		{
			continue;
		}
		FResourceSizeEx Size(EResourceSizeMode::Type::Exclusive);
		Object->GetResourceSizeEx(Size);
		AssetBytes.FindOrAdd(Outer->GetFName()) += Size.GetTotalMemoryBytes();
	}

	TArray<TSharedPtr<FJsonValue>> LevelJson;
	int64 TotalBytes = 0;
	const bool bObjectScanTruncated = !ObjectStop.IsEmpty();
	for (const FPerfLevelDeps& Deps : LevelDeps)
	{
		int64 Bytes = 0;
		int32 AssetCount = 0;
		for (const FName& PackageName : Deps.Visited)
		{
			if (const int64* Found = AssetBytes.Find(PackageName))
			{
				Bytes += *Found;
				++AssetCount;
			}
		}
		TotalBytes += Bytes;
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("package"), Deps.PackageName);
		Row->SetNumberField(TEXT("assets"), AssetCount);
		Row->SetNumberField(TEXT("dependencies"), Deps.Visited.Num());
		Row->SetNumberField(TEXT("bytes"), static_cast<double>(Bytes));
		Row->SetNumberField(TEXT("mb"), static_cast<double>(Bytes) / (1024.0 * 1024.0));
		Row->SetBoolField(TEXT("truncated"), Deps.bTruncated || bObjectScanTruncated);
		Row->SetStringField(TEXT("stopped_reason"), Deps.StopReason);
		LevelJson.Add(MakeShared<FJsonValueObject>(Row));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("mode"), Mode);
	Payload->SetBoolField(TEXT("pie_running"), bPieRunning);
	Payload->SetNumberField(TEXT("max_depth"), MaxDepth);
	const bool bLevelsTruncated = WorldLevels.Num() > 200;
	const bool bScanTruncated =
		bObjectScanTruncated || bAnyTruncated || bScanTimeExceeded || bLevelsTruncated;
	FString StopReason = ObjectStop;
	if (StopReason.IsEmpty() && bScanTimeExceeded)
	{
		StopReason = TEXT("time");
	}
	if (StopReason.IsEmpty() && bAnyTruncated)
	{
		StopReason = TEXT("dependencies");
	}
	if (StopReason.IsEmpty() && bLevelsTruncated)
	{
		StopReason = TEXT("levels");
	}
	Payload->SetNumberField(TEXT("max_dependencies"), MaxDependencies);
	Payload->SetNumberField(TEXT("max_objects"), MaxObjects);
	Payload->SetNumberField(TEXT("max_scan_seconds"), MaxScanSeconds);
	Payload->SetStringField(TEXT("scan_scope"), TEXT("level_dependencies"));
	Payload->SetNumberField(TEXT("scanned_objects"), ScannedObjects);
	Payload->SetNumberField(TEXT("sized_packages"), AssetBytes.Num());
	Payload->SetNumberField(TEXT("loaded_asset_packages"), AssetBytes.Num());
	Payload->SetNumberField(TEXT("levels_total"), WorldLevels.Num());
	Payload->SetNumberField(TEXT("levels_scanned"), LevelsScanned);
	Payload->SetArrayField(TEXT("levels"), LevelJson);
	Payload->SetNumberField(TEXT("total_bytes"), static_cast<double>(TotalBytes));
	Payload->SetNumberField(TEXT("total_mb"), static_cast<double>(TotalBytes) / (1024.0 * 1024.0));
	Payload->SetBoolField(TEXT("truncated"), bAnyTruncated);
	Payload->SetBoolField(TEXT("scan_truncated"), bScanTruncated);
	Payload->SetBoolField(TEXT("total_exact"), !bScanTruncated);
	Payload->SetStringField(TEXT("stopped_reason"), StopReason);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - StartSeconds) * 1000.0);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPPerfHandler::HandleCapturePhases(const TSharedPtr<FJsonObject>& Params)
{
	int32 MaxPhases = 20;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_phases"), 20, 1, 50, MaxPhases, ParamReadError0))
	{
		return ParamReadError0;
	}
	const bool bStop = FUnrealMCPUtils::GetBoolParam(Params, TEXT("stop"), false);
	if (State->bRunning)
	{
		if (!bStop)
		{
			return FUnrealMCPResult::Error(
				TEXT("CaptureRunning"),
				TEXT("A frame capture is running; pass stop=true to finish it before reading phases"));
		}
		RemoveSamplingTicker();
		FinishCapture(TEXT("stop"));
	}
	if (!State->bHasResult)
	{
		return FUnrealMCPResult::Error(TEXT("CaptureNotRunning"), TEXT("No frame capture was started"));
	}

	struct PhaseStart
	{
		FString Name;
		int32 Frame = 0;
	};
	const int32 Total = State->FrameMs.Num();
	TArray<PhaseStart> Starts;
	Starts.Add({TEXT("start"), 0});
	TArray<_PerfHandler::MarkerSample> Markers = State->Markers;
	Markers.Sort([](const _PerfHandler::MarkerSample& A, const _PerfHandler::MarkerSample& B)
	{
		return A.Frame < B.Frame;
	});
	for (const _PerfHandler::MarkerSample& Marker : Markers)
	{
		if (Marker.Frame <= 0 || Marker.Frame >= Total)
		{
			continue;
		}
		if (Starts.Last().Frame == Marker.Frame)
		{
			Starts.Last().Name = Marker.Name;
			continue;
		}
		Starts.Add({Marker.Name, Marker.Frame});
	}
	const int32 PhasesTotal = Starts.Num();
	const bool bTruncated = Starts.Num() > MaxPhases;
	if (bTruncated)
	{
		Starts.SetNum(MaxPhases);
	}

	TArray<TSharedPtr<FJsonValue>> Phases;
	for (int32 Index = 0; Index < Starts.Num(); ++Index)
	{
		const int32 StartFrame = Starts[Index].Frame;
		const int32 EndFrame =
			(Index + 1 < Starts.Num()) ? Starts[Index + 1].Frame : Total;
		if (EndFrame <= StartFrame)
		{
			continue;
		}
		TArray<float> Frames;
		TArray<float> Game;
		TArray<float> Render;
		TArray<float> Rhi;
		Frames.Reserve(EndFrame - StartFrame);
		Game.Reserve(EndFrame - StartFrame);
		Render.Reserve(EndFrame - StartFrame);
		Rhi.Reserve(EndFrame - StartFrame);
		float SumMs = 0.0f;
		int32 Hitches = 0;
		for (int32 FrameIndex = StartFrame; FrameIndex < EndFrame; ++FrameIndex)
		{
			const float FrameMs = State->FrameMs[FrameIndex];
			Frames.Add(FrameMs);
			SumMs += FrameMs;
			if (FrameMs >= State->FrameThresholdMs)
			{
				Hitches++;
			}
			if (State->GameMs.IsValidIndex(FrameIndex))
			{
				Game.Add(State->GameMs[FrameIndex]);
				Render.Add(State->RenderMs[FrameIndex]);
				Rhi.Add(State->RhiMs[FrameIndex]);
			}
		}
		auto P95 = [](TArray<float> Values) -> float
		{
			if (Values.Num() == 0)
			{
				return 0.0f;
			}
			Values.Sort();
			return _PerfHandler::Percentile(Values, 95.0);
		};

		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Index);
		Row->SetStringField(TEXT("name"), Starts[Index].Name);
		Row->SetNumberField(TEXT("start_frame"), StartFrame);
		Row->SetNumberField(TEXT("end_frame"), EndFrame);
		Row->SetNumberField(TEXT("frames"), Frames.Num());
		Row->SetNumberField(TEXT("duration_ms"), SumMs);
		Row->SetNumberField(
			TEXT("fps_avg"),
			Frames.Num() > 0 && SumMs > 0.0f ? 1000.0f * Frames.Num() / SumMs : 0.0f);
		Row->SetNumberField(TEXT("hitches"), Hitches);
		Row->SetObjectField(TEXT("frame"), _PerfHandler::StatsJson(Frames));
		if (State->bThreadTimesAvailable && Game.Num() > 0)
		{
			Row->SetNumberField(TEXT("game_p95"), P95(Game));
			Row->SetNumberField(TEXT("render_p95"), P95(Render));
			Row->SetNumberField(TEXT("rhi_p95"), P95(Rhi));
		}
		Phases.Add(MakeShared<FJsonValueObject>(Row));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("mode"), State->Mode);
	Payload->SetBoolField(TEXT("pie_running"), State->bPieRunning);
	Payload->SetNumberField(TEXT("frames"), Total);
	Payload->SetNumberField(TEXT("markers_total"), State->Markers.Num());
	Payload->SetNumberField(TEXT("threshold_ms"), State->FrameThresholdMs);
	Payload->SetBoolField(TEXT("truncated"), bTruncated);
	Payload->SetNumberField(TEXT("phases_total"), PhasesTotal);
	Payload->SetNumberField(TEXT("phases_dropped"), PhasesTotal - Starts.Num());
	Payload->SetArrayField(TEXT("phases"), Phases);
	Payload->SetObjectField(
		TEXT("window"),
		_PerfHandler::TimeWindowJson(State->StartUtc, State->EndUtc, State->StartLocal, State->EndLocal));
	return FUnrealMCPResult::Ok(Payload);
}
