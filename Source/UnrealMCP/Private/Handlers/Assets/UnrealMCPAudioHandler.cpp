#include "Handlers/Assets/UnrealMCPAudioHandler.h"

#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundConcurrency.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundMix.h"
#include "Sound/SoundNode.h"
#include "Sound/SoundNodeWavePlayer.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWave.h"
#include "Sound/DialogueVoice.h"
#include "Sound/DialogueWave.h"
#include "Sound/ReverbEffect.h"
#include "Utils/UnrealMCPUtils.h"

namespace _AudioHandler
{
	void CollectCueNodes(
		USoundNode* Node,
		int32 Depth,
		int32 MaxNodes,
		TArray<TSharedPtr<FJsonValue>>& Out,
		int32& OutTotal)
	{
		if (!Node)
		{
			return;
		}
		++OutTotal;
		if (Out.Num() < MaxNodes)
		{
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Node->GetName());
			Row->SetStringField(
				TEXT("class"), Node->GetClass() ? Node->GetClass()->GetName() : FString());
			Row->SetNumberField(TEXT("depth"), Depth);
			if (const USoundNodeWavePlayer* Player = Cast<USoundNodeWavePlayer>(Node))
			{
				const USoundWave* Wave = Player->GetSoundWave();
				Row->SetStringField(
					TEXT("sound_wave"), Wave ? Wave->GetPathName() : FString());
			}
			Out.Add(MakeShared<FJsonValueObject>(Row));
		}
		if (Depth >= 32)
		{
			return;
		}
		for (USoundNode* Child : Node->ChildNodes)
		{
			CollectCueNodes(Child, Depth + 1, MaxNodes, Out, OutTotal);
		}
	}
}

FUnrealMCPResult FUnrealMCPAudioHandler::Handle(
	const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info"))
	{
		return HandleGetInfo(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPAudioHandler::HandleGetInfo(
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
	USoundBase* Sound = Cast<USoundBase>(Object);
	const bool bKnownAudioAsset =
		Sound != nullptr
		|| Object->IsA<USoundClass>()
		|| Object->IsA<USoundAttenuation>()
		|| Object->IsA<USoundSubmixBase>()
		|| Object->IsA<USoundConcurrency>()
		|| Object->IsA<USoundMix>()
		|| Object->IsA<UReverbEffect>()
		|| Object->IsA<UDialogueWave>()
		|| Object->IsA<UDialogueVoice>();
	if (!bKnownAudioAsset)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotSoundAsset"),
			FString::Printf(TEXT("Asset '%s' is not a supported audio asset"), *Path));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), Object->GetName());
	Payload->SetStringField(TEXT("path"), Object->GetPathName());
	Payload->SetStringField(
		TEXT("class"), Object->GetClass() ? Object->GetClass()->GetName() : FString());
	Payload->SetStringField(
		TEXT("native_class"),
		Object->GetClass() ? Object->GetClass()->GetPathName() : FString());
	if (Sound)
	{
		Payload->SetNumberField(TEXT("duration"), Sound->GetDuration());
		Payload->SetStringField(
			TEXT("sound_class"),
			Sound->SoundClassObject ? Sound->SoundClassObject->GetPathName() : FString());
		Payload->SetStringField(
			TEXT("attenuation"),
			Sound->AttenuationSettings ? Sound->AttenuationSettings->GetPathName() : FString());
		Payload->SetStringField(
			TEXT("submix"),
			Sound->SoundSubmixObject ? Sound->SoundSubmixObject->GetPathName() : FString());
		Payload->SetBoolField(TEXT("debug"), Sound->bDebug != 0);
		TArray<TSharedPtr<FJsonValue>> Concurrency;
		for (const USoundConcurrency* Entry : Sound->ConcurrencySet)
		{
			if (Entry)
			{
				Concurrency.Add(MakeShared<FJsonValueString>(Entry->GetPathName()));
			}
		}
		Payload->SetArrayField(TEXT("concurrency"), Concurrency);
		Payload->SetNumberField(TEXT("concurrency_total"), Sound->ConcurrencySet.Num());
	}

	if (USoundWave* Wave = Cast<USoundWave>(Object))
	{
		Payload->SetNumberField(TEXT("sample_rate"), Wave->GetSampleRateForCurrentPlatform());
		Payload->SetNumberField(TEXT("num_channels"), Wave->NumChannels);
		Payload->SetBoolField(TEXT("looping"), Wave->bLooping != 0);
		Payload->SetBoolField(TEXT("streaming"), Wave->bStreaming != 0);
		Payload->SetBoolField(TEXT("procedural"), Wave->bProcedural != 0);
		Payload->SetNumberField(TEXT("compression_quality"), Wave->CompressionQuality);
		Payload->SetNumberField(TEXT("raw_pcm_bytes"), Wave->RawPCMDataSize);
	}

	if (USoundCue* Cue = Cast<USoundCue>(Object))
	{
		Payload->SetNumberField(TEXT("volume_multiplier"), Cue->VolumeMultiplier);
		Payload->SetNumberField(TEXT("pitch_multiplier"), Cue->PitchMultiplier);
		Payload->SetBoolField(TEXT("prime_on_load"), Cue->bPrimeOnLoad != 0);
		int32 MaxNodes = 200;
		FUnrealMCPResult ParamReadError0;
		if (!FUnrealMCPUtils::ReadIntRange(
				Params, TEXT("max_nodes"), 200, 1, 2000, MaxNodes, ParamReadError0))
		{
			return ParamReadError0;
		}
		TArray<TSharedPtr<FJsonValue>> Nodes;
		int32 NodeTotal = 0;
		_AudioHandler::CollectCueNodes(Cue->FirstNode, 0, MaxNodes, Nodes, NodeTotal);
		Payload->SetArrayField(TEXT("nodes"), Nodes);
		Payload->SetNumberField(TEXT("nodes_total"), NodeTotal);
		Payload->SetBoolField(TEXT("nodes_truncated"), NodeTotal > Nodes.Num());
		Payload->SetStringField(
			TEXT("first_node"), Cue->FirstNode ? Cue->FirstNode->GetName() : FString());
	}

	if (USoundClass* SoundClass = Cast<USoundClass>(Object))
	{
		Payload->SetStringField(
			TEXT("parent_class"),
			SoundClass->ParentClass ? SoundClass->ParentClass->GetPathName() : FString());
	}

	TSharedPtr<FJsonObject> Properties;
	FString PropertyError;
	if (FUnrealMCPUtils::EditableObjectToJson(Object, Properties, PropertyError))
	{
		Payload->SetObjectField(TEXT("properties"), Properties);
	}
	return FUnrealMCPResult::Ok(Payload);
}
