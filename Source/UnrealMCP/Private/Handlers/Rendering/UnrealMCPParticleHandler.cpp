#include "Handlers/Rendering/UnrealMCPParticleHandler.h"

#include "Materials/MaterialInterface.h"
#include "Particles/ParticleEmitter.h"
#include "Particles/ParticleLODLevel.h"
#include "Particles/ParticleModule.h"
#include "Particles/ParticleModuleRequired.h"
#include "Particles/ParticleSystem.h"
#include "Particles/TypeData/ParticleModuleTypeDataBase.h"
#include "Utils/UnrealMCPUtils.h"

FUnrealMCPResult FUnrealMCPParticleHandler::Handle(
	const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info"))
	{
		return HandleGetInfo(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPParticleHandler::HandleGetInfo(
	const TSharedPtr<FJsonObject>& Params) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Exact asset path is required"));
	}
	FString Error;
	UObject* Object = FUnrealMCPUtils::LoadAsset(Path, Error);
	if (!Object)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	UParticleSystem* System = Cast<UParticleSystem>(Object);
	if (!System)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotParticleSystem"),
			FString::Printf(TEXT("Asset '%s' is not a Cascade Particle System"), *Path));
	}

	int32 MaxEmitters = 200;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_emitters"), 200, 1, 2000, MaxEmitters, ParamReadError0))
	{
		return ParamReadError0;
	}
	int32 MaxModules = 50;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_modules"), 50, 1, 500, MaxModules, ParamReadError1))
	{
		return ParamReadError1;
	}

	TArray<TSharedPtr<FJsonValue>> Emitters;
	int32 EmitterTotal = 0;
	for (UParticleEmitter* Emitter : System->Emitters)
	{
		if (!Emitter)
		{
			continue;
		}
		++EmitterTotal;
		if (Emitters.Num() >= MaxEmitters)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetNumberField(TEXT("index"), Emitters.Num());
		Row->SetStringField(TEXT("name"), Emitter->EmitterName.ToString());
		Row->SetStringField(
			TEXT("class"), Emitter->GetClass() ? Emitter->GetClass()->GetName() : FString());
#if WITH_EDITORONLY_DATA
		Row->SetBoolField(TEXT("collapsed"), Emitter->bCollapsed != 0);
#endif
		Row->SetNumberField(TEXT("lod_levels"), Emitter->LODLevels.Num());

		const UParticleLODLevel* LOD = Emitter->LODLevels.Num() > 0 ? Emitter->LODLevels[0] : nullptr;
		if (LOD)
		{
			Row->SetBoolField(TEXT("enabled"), LOD->bEnabled != 0);
			const FString TypeDataClass =
				LOD->TypeDataModule && LOD->TypeDataModule->GetClass()
					? LOD->TypeDataModule->GetClass()->GetName()
					: FString(TEXT("sprite"));
			Row->SetStringField(TEXT("type_data"), TypeDataClass);
			const int32 ModuleTotal = LOD->Modules.Num() + 1;
			TArray<TSharedPtr<FJsonValue>> Modules;
			if (LOD->RequiredModule)
			{
				Modules.Add(MakeShared<FJsonValueString>(LOD->RequiredModule->GetClass()->GetName()));
				Row->SetNumberField(TEXT("duration"), LOD->RequiredModule->EmitterDuration);
				Row->SetNumberField(TEXT("loops"), LOD->RequiredModule->EmitterLoops);
				Row->SetNumberField(TEXT("delay"), LOD->RequiredModule->EmitterDelay);
				Row->SetStringField(
					TEXT("material"),
					LOD->RequiredModule->Material
						? LOD->RequiredModule->Material->GetPathName()
						: FString());
			}
			for (const UParticleModule* Module : LOD->Modules)
			{
				if (Modules.Num() >= MaxModules)
				{
					break;
				}
				if (Module && Module->GetClass())
				{
					Modules.Add(MakeShared<FJsonValueString>(Module->GetClass()->GetName()));
				}
			}
			Row->SetArrayField(TEXT("modules"), Modules);
			Row->SetNumberField(TEXT("modules_total"), ModuleTotal);
			Row->SetBoolField(TEXT("modules_truncated"), ModuleTotal > Modules.Num());
		}
		Emitters.Add(MakeShared<FJsonValueObject>(Row));
	}

	TArray<TSharedPtr<FJsonValue>> LODDistances;
	for (const float Distance : System->LODDistances)
	{
		LODDistances.Add(MakeShared<FJsonValueNumber>(Distance));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), System->GetName());
	Payload->SetStringField(TEXT("path"), System->GetPathName());
	Payload->SetStringField(TEXT("class"), TEXT("ParticleSystem"));
	Payload->SetNumberField(TEXT("emitter_count"), EmitterTotal);
	Payload->SetArrayField(TEXT("emitters"), Emitters);
	Payload->SetBoolField(TEXT("emitters_truncated"), EmitterTotal > Emitters.Num());
	Payload->SetNumberField(TEXT("lod_count"), System->LODSettings.Num());
	Payload->SetArrayField(TEXT("lod_distances"), LODDistances);
	Payload->SetNumberField(TEXT("warmup_time"), System->WarmupTime);
	Payload->SetNumberField(TEXT("update_time_fps"), System->UpdateTime_FPS);
	return FUnrealMCPResult::Ok(Payload);
}
