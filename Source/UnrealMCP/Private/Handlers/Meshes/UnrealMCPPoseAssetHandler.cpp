#include "Handlers/Meshes/UnrealMCPPoseAssetHandler.h"

#include "Animation/PoseAsset.h"
#include "Utils/UnrealMCPUtils.h"

FUnrealMCPResult FUnrealMCPPoseAssetHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("get_info"))
	{
		return HandleGetInfo(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPPoseAssetHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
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
	UPoseAsset* PoseAsset = Cast<UPoseAsset>(Object);
	if (!PoseAsset)
	{
		return FUnrealMCPResult::Error(
			TEXT("NotPoseAsset"),
			FString::Printf(TEXT("Asset '%s' is not a Pose Asset"), *Path));
	}

	int32 MaxNames = 200;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_names"), 200, 1, 2000, MaxNames, ParamReadError0))
	{
		return ParamReadError0;
	}
	const TArray<FSmartName> PoseNames = PoseAsset->GetPoseNames();
	TArray<TSharedPtr<FJsonValue>> Poses;
	for (const FSmartName& Name : PoseNames)
	{
		if (Poses.Num() >= MaxNames)
		{
			break;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("name"), Name.DisplayName.ToString());
		Poses.Add(MakeShared<FJsonValueObject>(Row));
	}

	const TArray<FName> TrackNames = PoseAsset->GetTrackNames();
	TArray<TSharedPtr<FJsonValue>> Tracks;
	for (const FName& Track : TrackNames)
	{
		if (Tracks.Num() >= MaxNames)
		{
			break;
		}
		Tracks.Add(MakeShared<FJsonValueString>(Track.ToString()));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("name"), PoseAsset->GetName());
	Payload->SetStringField(TEXT("path"), PoseAsset->GetPathName());
	Payload->SetNumberField(TEXT("pose_count"), PoseAsset->GetNumPoses());
	Payload->SetNumberField(TEXT("curve_count"), PoseAsset->GetNumCurves());
	Payload->SetNumberField(TEXT("track_count"), PoseAsset->GetNumTracks());
	Payload->SetBoolField(TEXT("additive"), PoseAsset->IsValidAdditive());
	Payload->SetNumberField(TEXT("base_pose_index"), PoseAsset->GetBasePoseIndex());
	Payload->SetArrayField(TEXT("poses"), Poses);
	Payload->SetArrayField(TEXT("tracks"), Tracks);
	Payload->SetNumberField(TEXT("poses_count"), Poses.Num());
	Payload->SetNumberField(TEXT("tracks_count"), Tracks.Num());
	Payload->SetBoolField(
		TEXT("truncated"),
		Poses.Num() < PoseNames.Num() || Tracks.Num() < TrackNames.Num());
	return FUnrealMCPResult::Ok(Payload);
}
