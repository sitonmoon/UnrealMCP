// Methods split out of UnrealMCPNiagaraHandler.cpp as an independent translation unit.
#include "Handlers/Rendering/UnrealMCPNiagaraHandler.h"

#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_Niagara.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraComponentRendererProperties.h"
#include "NiagaraCommon.h"
#include "NiagaraConstants.h"
#include "NiagaraDataInterface2DArrayTexture.h"
#include "NiagaraDataInterfaceAudioPlayer.h"
#include "NiagaraDataInterfaceColorCurve.h"
#include "NiagaraDataInterfaceCubeTexture.h"
#include "NiagaraDataInterfaceCurve.h"
#include "NiagaraDataInterfaceSkeletalMesh.h"
#include "NiagaraDataInterfaceStaticMesh.h"
#include "NiagaraDataInterfaceTexture.h"
#include "NiagaraDataInterfaceVector2DCurve.h"
#include "NiagaraDataInterfaceVector4Curve.h"
#include "NiagaraDataInterfaceVectorCurve.h"
#include "NiagaraDataInterfaceVectorField.h"
#include "NiagaraDataInterfaceVolumeTexture.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraEmitter.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraGraph.h"
#include "NiagaraLightRendererProperties.h"
#include "NiagaraMeshRendererProperties.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeInput.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraParameterMapHistory.h"
#include "NiagaraRibbonRendererProperties.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraScriptVariable.h"
#include "NiagaraParameterStore.h"
#include "NiagaraSimulationStageBase.h"
#include "NiagaraSpriteRendererProperties.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemEditorData.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraTypes.h"
#include "NiagaraUserRedirectionParameterStore.h"
#include "NiagaraVariant.h"
#include "Components/SceneComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Engine/Texture2DArray.h"
#include "Engine/TextureCube.h"
#include "Engine/VolumeTexture.h"
#include "Misc/PackageName.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundConcurrency.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "VectorField/VectorField.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "Handlers/Rendering/UnrealMCPNiagaraHandlerShared.h"

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleSetDataInterfaceAsset(const TSharedPtr<FJsonObject>& Params) const
{
	if (Params->HasField(TEXT("stage")))
	{
		TSharedPtr<FJsonObject> Forwarded = MakeShared<FJsonObject>();
		Forwarded->Values = Params->Values;
		const FString InputName = FUnrealMCPUtils::GetStringParam(Params, TEXT("input"));
		if (!InputName.IsEmpty())
		{
			Forwarded->SetStringField(TEXT("name"), InputName);
		}
		return HandleSetModuleData(Forwarded);
	}

	FString Error;
	UObject* Asset = LoadObjectAsset(Params, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	const bool bSystem = Asset->IsA<UNiagaraSystem>();
	if (!bSystem && !Asset->IsA<UNiagaraEmitter>())
	{
		return FUnrealMCPResult::Error(
			TEXT("NotNiagaraAsset"),
			FString::Printf(TEXT("Asset '%s' is not a Niagara System or Niagara Emitter"), *Asset->GetPathName()));
	}

	const FString Name = _NiagaraHandler::ShortUserName(FUnrealMCPUtils::GetStringParam(Params, TEXT("name")));
	FString Code;
	if (!_NiagaraHandler::ValidateUserName(Name, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (!Params->HasField(TEXT("asset")))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("asset is required"));
	}
	const FString AssetPath = FUnrealMCPUtils::GetStringParam(Params, TEXT("asset"));
	const FString Alias = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	UObject* NewAsset = nullptr;
	if (!AssetPath.IsEmpty())
	{
		if (AssetPath.Contains(TEXT("*")))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("asset must be an exact asset path"));
		}
		NewAsset = FUnrealMCPUtils::LoadAsset(AssetPath, Error);
		if (!NewAsset)
		{
			return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
		}
	}

	TArray<UNiagaraDataInterface*> Candidates;
	TArray<FString> Names;
	TArray<FString> Sources;
	_NiagaraHandler::ScanBudget CandidateBudget;
	_NiagaraHandler::CollectDataInterfaceCandidates(Asset, Name, Candidates, Names, Sources, CandidateBudget);
	if (Candidates.Num() == 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("ParameterNotFound"),
			FString::Printf(TEXT("Data interface parameter '%s' was not found"), *Name)
				+ FUnrealMCPUtils::SuggestNames(Names, Name),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("parameter"),
				Name,
				FUnrealMCPUtils::SuggestNameMatches(Names, Name)));
	}
	if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}
	for (UNiagaraDataInterface* Data : Candidates)
	{
		if (!_NiagaraHandler::ApplyDataAsset(Data, NewAsset, Alias, Code, Error))
		{
			return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("UnsupportedType") : Code, Error);
		}
	}

	_NiagaraHandler::DataInterfaceRow Row = _NiagaraHandler::MakeDataInterfaceRow(
		Candidates[0],
		TEXT("User.") + Name,
		TEXT("user_parameter"),
		bSystem ? TEXT("system") : TEXT("emitter"),
		FString(),
		FString(),
		Sources.Num() > 0 ? Sources[0] : FString());
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("parameter"), TEXT("User.") + Name);
	Payload->SetObjectField(TEXT("data_interface"), _NiagaraHandler::DataInterfaceRowJson(Row));
	if (UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset))
	{
		return _NiagaraHandler::FinishExisting(System, Params, Payload);
	}
	UNiagaraSystem::RequestCompileForEmitter(Cast<UNiagaraEmitter>(Asset));
	Payload->SetBoolField(TEXT("compiled"), false);
	Payload->SetStringField(TEXT("compile_skipped"), TEXT("emitter asset"));
	return FUnrealMCPUtils::FinishAssetWrite(Asset, Params, Payload);
}

FUnrealMCPResult FUnrealMCPNiagaraHandler::HandleRepointAsset(const TSharedPtr<FJsonObject>& Params) const
{
	FString Error;
	UObject* Asset = LoadObjectAsset(Params, Error);
	if (!Asset)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
	}
	UNiagaraSystem* System = Cast<UNiagaraSystem>(Asset);
	UNiagaraEmitter* Emitter = Cast<UNiagaraEmitter>(Asset);
	if (!System && !Emitter)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotNiagaraAsset"),
			FString::Printf(TEXT("Asset '%s' is not a Niagara System or Niagara Emitter"), *Asset->GetPathName()));
	}

	const FString SourcePathParam = FUnrealMCPUtils::GetStringParam(Params, TEXT("source_asset"));
	const FString TargetPathParam = FUnrealMCPUtils::GetStringParam(Params, TEXT("target_asset"));
	if (SourcePathParam.IsEmpty() || TargetPathParam.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("source_asset and target_asset are required"));
	}
	UObject* Source = FUnrealMCPUtils::LoadAsset(SourcePathParam, Error);
	FString SourceObjectPath;
	FString SourcePackagePath;
	const bool bSourceResolved = Source != nullptr;
	if (Source)
	{
		SourceObjectPath = Source->GetPathName();
		SourcePackagePath = Source->GetOutermost() ? Source->GetOutermost()->GetName() : SourceObjectPath;
	}
	else if (!_NiagaraHandler::NormalizeAssetPath(SourcePathParam, SourceObjectPath, SourcePackagePath))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("source_asset must be a /Game or /Engine asset path"));
	}
	UObject* Target = FUnrealMCPUtils::LoadAsset(TargetPathParam, Error);
	if (!Target)
	{
		return FUnrealMCPResult::Error(TEXT("AssetNotFound"), TEXT("target_asset: ") + Error);
	}
	const FString TargetPath = Target->GetPathName();
	if (SourceObjectPath.Equals(TargetPath, ESearchCase::CaseSensitive))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("source_asset and target_asset must differ"));
	}

	const bool bDryRun = FUnrealMCPUtils::GetBoolParam(Params, TEXT("dry_run"), true);
	UPackage* Package = Asset->GetOutermost();

	TArray<_NiagaraHandler::DataInterfaceRepoint> Matches;
	if (Package)
	{
		ForEachObjectWithPackage(Package, [&Matches, &SourceObjectPath, &SourcePackagePath](UObject* Object)
		{
			UNiagaraDataInterface* Data = Cast<UNiagaraDataInterface>(Object);
			if (!Data)
			{
				return true;
			}
			TArray<const _NiagaraHandler::DataAssetProperty*> Properties;
			_NiagaraHandler::FindDataAssetProperties(Data->GetClass(), Properties);
			for (const _NiagaraHandler::DataAssetProperty* Property : Properties)
			{
				const FString Path = _NiagaraHandler::ReadAssetPropertyPath(Data, Property->Property);
				if (_NiagaraHandler::AssetPathMatches(Path, SourceObjectPath, SourcePackagePath))
				{
					_NiagaraHandler::DataInterfaceRepoint& Match = Matches.AddDefaulted_GetRef();
					Match.Data = Data;
					Match.Property = Property;
					Match.OldPath = Path;
				}
			}
			return true;
		}, true);
	}

	TArray<TSharedPtr<FJsonValue>> Modified;
	Modified.Reserve(Matches.Num());
	for (const _NiagaraHandler::DataInterfaceRepoint& Match : Matches)
	{
		if (Match.Property->AssetClass && !Target->IsA(Match.Property->AssetClass))
		{
			return FUnrealMCPResult::Error(
				TEXT("TypeMismatch"),
				FString::Printf(
					TEXT("Asset '%s' is not a %s"),
					*Target->GetPathName(),
					*Match.Property->AssetClass->GetName()));
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("data_interface"), Match.Data->GetPathName());
		Row->SetStringField(
			TEXT("outer"),
			Match.Data->GetOuter() ? Match.Data->GetOuter()->GetPathName() : FString());
		Row->SetStringField(TEXT("di_class"), Match.Data->GetClass()->GetName());
		Row->SetStringField(TEXT("property"), Match.Property->Alias);
		Row->SetStringField(TEXT("old_asset"), Match.OldPath);
		Row->SetStringField(TEXT("new_asset"), Target->GetPathName());
		Modified.Add(MakeShared<FJsonValueObject>(Row));
	}

	if (!bDryRun && Matches.Num() > 0)
	{
		if (!FUnrealMCPUtils::CheckoutForEdit(Asset, Error))
		{
			return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
		}
		for (const _NiagaraHandler::DataInterfaceRepoint& Match : Matches)
		{
			FString Code;
			if (!_NiagaraHandler::ApplyDataAsset(Match.Data, Target, Match.Property->Alias, Code, Error))
			{
				return FUnrealMCPResult::Error(Code.IsEmpty() ? TEXT("UnsupportedType") : Code, Error);
			}
		}
	}
	const int32 Remaining = _NiagaraHandler::CountDataInterfaceReferences(
		Asset, SourceObjectPath, SourcePackagePath);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Asset->GetPathName());
	Payload->SetStringField(TEXT("source_asset"), SourceObjectPath);
	Payload->SetBoolField(TEXT("source_resolved"), bSourceResolved);
	Payload->SetStringField(TEXT("target_asset"), TargetPath);
	Payload->SetBoolField(TEXT("dry_run"), bDryRun);
	Payload->SetArrayField(TEXT("modified"), Modified);
	Payload->SetNumberField(TEXT("modified_total"), Modified.Num());
	Payload->SetNumberField(TEXT("remaining_source_references"), Remaining);
	if (bDryRun || Matches.Num() == 0)
	{
		Payload->SetBoolField(TEXT("compile_requested"), false);
		Payload->SetBoolField(TEXT("save_requested"), false);
		Payload->SetBoolField(TEXT("saved"), false);
		Payload->SetBoolField(TEXT("dirty"), Package ? Package->IsDirty() : false);
		return FUnrealMCPResult::Ok(Payload);
	}
	if (System)
	{
		return _NiagaraHandler::FinishExisting(System, Params, Payload);
	}
	UNiagaraSystem::RequestCompileForEmitter(Emitter);
	Payload->SetBoolField(TEXT("compiled"), false);
	Payload->SetStringField(TEXT("compile_skipped"), TEXT("emitter asset"));
	return FUnrealMCPUtils::FinishAssetWrite(Asset, Params, Payload);
}
