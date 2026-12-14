#include "Handlers/Rendering/UnrealMCPNiagaraHandler.h"
#include "Handlers/Rendering/UnrealMCPNiagaraHandlerShared.h"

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

namespace _NiagaraHandler
{
const TCHAR* RibbonFacingName(ENiagaraRibbonFacingMode Facing){
		switch (Facing)
		{
		case ENiagaraRibbonFacingMode::Custom:
			return TEXT("custom");
		case ENiagaraRibbonFacingMode::CustomSideVector:
			return TEXT("custom_side");
		default:
			return TEXT("screen");
		}
	}

const TCHAR* RibbonShapeName(ENiagaraRibbonShapeMode Shape){
		switch (Shape)
		{
		case ENiagaraRibbonShapeMode::MultiPlane:
			return TEXT("multi_plane");
		case ENiagaraRibbonShapeMode::Tube:
			return TEXT("tube");
		case ENiagaraRibbonShapeMode::Custom:
			return TEXT("custom");
		default:
			return TEXT("plane");
		}
	}

const TCHAR* DrawDirectionName(ENiagaraRibbonDrawDirection Direction){
		return Direction == ENiagaraRibbonDrawDirection::BackToFront ? TEXT("back_to_front") : TEXT("front_to_back");
	}

FString RendererTypeName(const UNiagaraRendererProperties* Renderer){
		if (Renderer->IsA<UNiagaraSpriteRendererProperties>())
		{
			return TEXT("sprite");
		}
		if (Renderer->IsA<UNiagaraMeshRendererProperties>())
		{
			return TEXT("mesh");
		}
		if (Renderer->IsA<UNiagaraRibbonRendererProperties>())
		{
			return TEXT("ribbon");
		}
		if (Renderer->IsA<UNiagaraLightRendererProperties>())
		{
			return TEXT("light");
		}
		if (Renderer->IsA<UNiagaraComponentRendererProperties>())
		{
			return TEXT("component");
		}
		return TEXT("other");
	}

FString AssetPath(const UObject* Object){
		return Object ? Object->GetPathName() : FString();
	}

bool ReadOptionalString(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, FString& OutValue, FString& OutCode, FString& OutError){
		if (!Params->HasField(Key))
		{
			bPresent = false;
			return true;
		}
		bPresent = true;
		const TSharedPtr<FJsonValue> Value = Params->TryGetField(Key);
		if (!Value.IsValid() || Value->IsNull())
		{
			OutValue.Reset();
			return true;
		}
		if (Value->Type != EJson::String)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be a string"), Key);
			return false;
		}
		OutValue = Value->AsString();
		return true;
	}

bool ReadBoolField(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, bool& OutValue, FString& OutCode, FString& OutError){
		if (!Params->HasField(Key))
		{
			bPresent = false;
			return true;
		}
		bPresent = true;
		if (!Params->TryGetBoolField(Key, OutValue))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be a bool"), Key);
			return false;
		}
		return true;
	}

bool ReadVectorField(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, const TArray<const TCHAR*>& Components, bool& bPresent, TArray<float>& OutValues, FString& OutCode, FString& OutError){
		if (!Params->HasField(Key))
		{
			bPresent = false;
			return true;
		}
		bPresent = true;
		if (!ReadVectorObject(Params->TryGetField(Key), Components, OutValues, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		return true;
	}

bool LoadMaterial(const FString& Path, UMaterialInterface*& OutMaterial, FString& OutCode, FString& OutError){
		OutMaterial = nullptr;
		if (Path.IsEmpty())
		{
			return true;
		}
		if (Path.Contains(TEXT("*")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("material must be an exact asset path");
			return false;
		}
		UObject* Asset = FUnrealMCPUtils::LoadAsset(Path, OutError);
		OutMaterial = Cast<UMaterialInterface>(Asset);
		if (!OutMaterial)
		{
			OutCode = Asset ? TEXT("NotMaterial") : TEXT("AssetNotFound");
			if (Asset)
			{
				OutError = FString::Printf(TEXT("Asset '%s' is not a material"), *Asset->GetPathName());
			}
			return false;
		}
		return true;
	}

bool LoadStaticMesh(const FString& Path, UStaticMesh*& OutMesh, FString& OutCode, FString& OutError){
		OutMesh = nullptr;
		if (Path.IsEmpty())
		{
			return true;
		}
		if (Path.Contains(TEXT("*")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("mesh must be an exact asset path");
			return false;
		}
		UObject* Asset = FUnrealMCPUtils::LoadAsset(Path, OutError);
		OutMesh = Cast<UStaticMesh>(Asset);
		if (!OutMesh)
		{
			OutCode = Asset ? TEXT("NotStaticMesh") : TEXT("AssetNotFound");
			if (Asset)
			{
				OutError = FString::Printf(TEXT("Asset '%s' is not a static mesh"), *Asset->GetPathName());
			}
			return false;
		}
		return true;
	}

bool RejectRendererField(const TSharedPtr<FJsonObject>& Params, const TCHAR* Field, const FString& TypeName, FString& OutCode, FString& OutError){
		if (!Params->HasField(Field))
		{
			return false;
		}
		OutCode = TEXT("InvalidRequest");
		OutError = FString::Printf(TEXT("%s is not valid for %s"), Field, *TypeName);
		return true;
	}

bool ReadOptionalSignedInt(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, int32& OutValue, FString& OutCode, FString& OutError){
		if (!Params->HasField(Key))
		{
			bPresent = false;
			return true;
		}
		bPresent = true;
		const TSharedPtr<FJsonValue> Value = Params->TryGetField(Key);
		double Number = 0.0;
		if (!Value.IsValid() || !Value->TryGetNumber(Number) || !FMath::IsFinite(Number))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be an integer"), Key);
			return false;
		}
		const double Rounded = FMath::RoundToDouble(Number);
		if (!FMath::IsNearlyEqual(Number, Rounded) || Rounded < static_cast<double>(MIN_int32) || Rounded > static_cast<double>(MAX_int32))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be an integer"), Key);
			return false;
		}
		OutValue = static_cast<int32>(Rounded);
		return true;
	}

bool ReadNonNegativeFloat(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, float& OutValue, FString& OutCode, FString& OutError){
		if (!Params->HasField(Key))
		{
			bPresent = false;
			return true;
		}
		bPresent = true;
		const TSharedPtr<FJsonValue> Value = Params->TryGetField(Key);
		double Number = 0.0;
		if (!Value.IsValid() || !Value->TryGetNumber(Number) || !FMath::IsFinite(Number) || Number < 0.0)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be a non-negative number"), Key);
			return false;
		}
		OutValue = static_cast<float>(Number);
		return true;
	}

bool ReadRendererPatch(const TSharedPtr<FJsonObject>& Params, const FString& TypeName, bool bRequireAny, RendererPatch& OutPatch, FString& OutCode, FString& OutError){
		const bool bSprite = TypeName == TEXT("sprite");
		const bool bMesh = TypeName == TEXT("mesh");
		const bool bRibbon = TypeName == TEXT("ribbon");
		const bool bLight = TypeName == TEXT("light");
		const bool bComponent = TypeName == TEXT("component");
		const TCHAR* LightFields[] = {
			TEXT("inverse_squared_falloff"), TEXT("affects_translucency"), TEXT("alpha_scales_brightness"),
			TEXT("radius_scale"), TEXT("default_exponent"), TEXT("color_add"),
		};
		const TCHAR* ComponentFields[] = {
			TEXT("component_class"), TEXT("component_count_limit"), TEXT("assign_on_particle_id"),
			TEXT("only_create_on_spawn"), TEXT("visualize_components"),
		};
		auto RejectListed = [&](const TCHAR* const* Fields, int32 Count) -> bool
		{
			for (int32 FieldIndex = 0; FieldIndex < Count; ++FieldIndex)
			{
				if (RejectRendererField(Params, Fields[FieldIndex], TypeName, OutCode, OutError))
				{
					return true;
				}
			}
			return false;
		};
		if (bSprite || bMesh || bRibbon)
		{
			if (RejectListed(LightFields, UE_ARRAY_COUNT(LightFields))
				|| RejectListed(ComponentFields, UE_ARRAY_COUNT(ComponentFields))
				|| RejectRendererField(Params, TEXT("renderer_visibility"), TypeName, OutCode, OutError))
			{
				return false;
			}
		}
		if (bSprite)
		{
			if (RejectRendererField(Params, TEXT("mesh"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("scale"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("shape"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("draw_direction"), TypeName, OutCode, OutError))
			{
				return false;
			}
		}
		else if (bMesh)
		{
			if (RejectRendererField(Params, TEXT("alignment"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sub_image_size"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sub_image_blend"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("pivot"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("shape"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("draw_direction"), TypeName, OutCode, OutError))
			{
				return false;
			}
		}
		else if (bRibbon)
		{
			if (RejectRendererField(Params, TEXT("alignment"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sort_mode"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sub_image_size"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sub_image_blend"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("pivot"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("mesh"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("scale"), TypeName, OutCode, OutError))
			{
				return false;
			}
		}
		else if (bLight)
		{
			if (RejectRendererField(Params, TEXT("material"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("alignment"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("facing_mode"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sort_mode"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sub_image_size"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sub_image_blend"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("pivot"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("mesh"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("scale"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("shape"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("draw_direction"), TypeName, OutCode, OutError)
				|| RejectListed(ComponentFields, UE_ARRAY_COUNT(ComponentFields)))
			{
				return false;
			}
		}
		else if (bComponent)
		{
			if (RejectRendererField(Params, TEXT("material"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("alignment"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("facing_mode"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sort_mode"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sub_image_size"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("sub_image_blend"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("pivot"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("mesh"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("scale"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("shape"), TypeName, OutCode, OutError)
				|| RejectRendererField(Params, TEXT("draw_direction"), TypeName, OutCode, OutError)
				|| RejectListed(LightFields, UE_ARRAY_COUNT(LightFields)))
			{
				return false;
			}
		}

		FString MaterialPath;
		if (!ReadOptionalString(Params, TEXT("material"), OutPatch.bMaterial, MaterialPath, OutCode, OutError)
			|| (OutPatch.bMaterial && !LoadMaterial(MaterialPath, OutPatch.Material, OutCode, OutError)))
		{
			return false;
		}
		FString MeshPath;
		if (!ReadOptionalString(Params, TEXT("mesh"), OutPatch.bMesh, MeshPath, OutCode, OutError)
			|| (OutPatch.bMesh && !LoadStaticMesh(MeshPath, OutPatch.Mesh, OutCode, OutError)))
		{
			return false;
		}
		if (!ReadBoolField(Params, TEXT("sub_image_blend"), OutPatch.bSubImageBlend, OutPatch.bSubImageBlendValue, OutCode, OutError))
		{
			return false;
		}

		TArray<float> SubImage;
		if (!ReadVectorField(Params, TEXT("sub_image_size"), {TEXT("x"), TEXT("y")}, OutPatch.bSubImageSize, SubImage, OutCode, OutError))
		{
			return false;
		}
		if (OutPatch.bSubImageSize)
		{
			OutPatch.SubImageSize = FVector2D(SubImage[0], SubImage[1]);
		}
		TArray<float> Pivot;
		if (!ReadVectorField(Params, TEXT("pivot"), {TEXT("x"), TEXT("y")}, OutPatch.bPivot, Pivot, OutCode, OutError))
		{
			return false;
		}
		if (OutPatch.bPivot)
		{
			OutPatch.Pivot = FVector2D(Pivot[0], Pivot[1]);
		}
		TArray<float> Scale;
		if (!ReadVectorField(Params, TEXT("scale"), {TEXT("x"), TEXT("y"), TEXT("z")}, OutPatch.bScale, Scale, OutCode, OutError))
		{
			return false;
		}
		if (OutPatch.bScale)
		{
			OutPatch.Scale = FVector(Scale[0], Scale[1], Scale[2]);
		}

		auto ReadEnum = [&Params, &OutCode, &OutError](const TCHAR* Key, bool& bPresent, auto&& Apply) -> bool
		{
			if (!Params->HasField(Key))
			{
				bPresent = false;
				return true;
			}
			bPresent = true;
			FString Text;
			if (!ReadOptionalString(Params, Key, bPresent, Text, OutCode, OutError) || Text.IsEmpty())
			{
				if (OutCode.IsEmpty())
				{
					OutCode = TEXT("InvalidRequest");
					OutError = FString::Printf(TEXT("%s is required"), Key);
				}
				return false;
			}
			if (!Apply(Text))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			return true;
		};

		if (bSprite && !ReadEnum(TEXT("alignment"), OutPatch.bAlignment, [&OutPatch, &OutError](const FString& Text)
		{
			const NamedValue<ENiagaraSpriteAlignment> Table[] = {
				{TEXT("unaligned"), ENiagaraSpriteAlignment::Unaligned},
				{TEXT("velocity"), ENiagaraSpriteAlignment::VelocityAligned},
				{TEXT("custom"), ENiagaraSpriteAlignment::CustomAlignment},
			};
			if (!ParseNamed(Text, Table, UE_ARRAY_COUNT(Table), OutPatch.Alignment))
			{
				OutError = TEXT("alignment must be unaligned, velocity, or custom");
				return false;
			}
			return true;
		}))
		{
			return false;
		}
		if (bSprite && !ReadEnum(TEXT("facing_mode"), OutPatch.bSpriteFacing, [&OutPatch, &OutError](const FString& Text)
		{
			const NamedValue<ENiagaraSpriteFacingMode> Table[] = {
				{TEXT("face_camera"), ENiagaraSpriteFacingMode::FaceCamera},
				{TEXT("face_camera_plane"), ENiagaraSpriteFacingMode::FaceCameraPlane},
				{TEXT("custom"), ENiagaraSpriteFacingMode::CustomFacingVector},
				{TEXT("face_camera_position"), ENiagaraSpriteFacingMode::FaceCameraPosition},
				{TEXT("face_camera_distance_blend"), ENiagaraSpriteFacingMode::FaceCameraDistanceBlend},
			};
			if (!ParseNamed(Text, Table, UE_ARRAY_COUNT(Table), OutPatch.SpriteFacing))
			{
				OutError = TEXT("facing_mode must be face_camera, face_camera_plane, custom, face_camera_position, or face_camera_distance_blend");
				return false;
			}
			return true;
		}))
		{
			return false;
		}
		if (bMesh && !ReadEnum(TEXT("facing_mode"), OutPatch.bMeshFacing, [&OutPatch, &OutError](const FString& Text)
		{
			const NamedValue<ENiagaraMeshFacingMode> Table[] = {
				{TEXT("default"), ENiagaraMeshFacingMode::Default},
				{TEXT("velocity"), ENiagaraMeshFacingMode::Velocity},
				{TEXT("camera_position"), ENiagaraMeshFacingMode::CameraPosition},
				{TEXT("camera_plane"), ENiagaraMeshFacingMode::CameraPlane},
			};
			if (!ParseNamed(Text, Table, UE_ARRAY_COUNT(Table), OutPatch.MeshFacing))
			{
				OutError = TEXT("facing_mode must be default, velocity, camera_position, or camera_plane");
				return false;
			}
			return true;
		}))
		{
			return false;
		}
		if (bRibbon && !ReadEnum(TEXT("facing_mode"), OutPatch.bRibbonFacing, [&OutPatch, &OutError](const FString& Text)
		{
			const NamedValue<ENiagaraRibbonFacingMode> Table[] = {
				{TEXT("screen"), ENiagaraRibbonFacingMode::Screen},
				{TEXT("custom"), ENiagaraRibbonFacingMode::Custom},
				{TEXT("custom_side"), ENiagaraRibbonFacingMode::CustomSideVector},
			};
			if (!ParseNamed(Text, Table, UE_ARRAY_COUNT(Table), OutPatch.RibbonFacing))
			{
				OutError = TEXT("facing_mode must be screen, custom, or custom_side");
				return false;
			}
			return true;
		}))
		{
			return false;
		}
		if ((bSprite || bMesh) && !ReadEnum(TEXT("sort_mode"), OutPatch.bSort, [&OutPatch, &OutError](const FString& Text)
		{
			const NamedValue<ENiagaraSortMode> Table[] = {
				{TEXT("none"), ENiagaraSortMode::None},
				{TEXT("view_depth"), ENiagaraSortMode::ViewDepth},
				{TEXT("view_distance"), ENiagaraSortMode::ViewDistance},
				{TEXT("custom_ascending"), ENiagaraSortMode::CustomAscending},
				{TEXT("custom_decending"), ENiagaraSortMode::CustomDecending},
			};
			if (!ParseNamed(Text, Table, UE_ARRAY_COUNT(Table), OutPatch.SortMode))
			{
				OutError = TEXT("sort_mode must be none, view_depth, view_distance, custom_ascending, or custom_decending");
				return false;
			}
			return true;
		}))
		{
			return false;
		}
		if (bRibbon && !ReadEnum(TEXT("shape"), OutPatch.bShape, [&OutPatch, &OutError](const FString& Text)
		{
			const NamedValue<ENiagaraRibbonShapeMode> Table[] = {
				{TEXT("plane"), ENiagaraRibbonShapeMode::Plane},
				{TEXT("multi_plane"), ENiagaraRibbonShapeMode::MultiPlane},
				{TEXT("tube"), ENiagaraRibbonShapeMode::Tube},
				{TEXT("custom"), ENiagaraRibbonShapeMode::Custom},
			};
			if (!ParseNamed(Text, Table, UE_ARRAY_COUNT(Table), OutPatch.Shape))
			{
				OutError = TEXT("shape must be plane, multi_plane, tube, or custom");
				return false;
			}
			return true;
		}))
		{
			return false;
		}
		if (bRibbon && !ReadEnum(TEXT("draw_direction"), OutPatch.bDrawDirection, [&OutPatch, &OutError](const FString& Text)
		{
			const NamedValue<ENiagaraRibbonDrawDirection> Table[] = {
				{TEXT("front_to_back"), ENiagaraRibbonDrawDirection::FrontToBack},
				{TEXT("back_to_front"), ENiagaraRibbonDrawDirection::BackToFront},
			};
			if (!ParseNamed(Text, Table, UE_ARRAY_COUNT(Table), OutPatch.DrawDirection))
			{
				OutError = TEXT("draw_direction must be front_to_back or back_to_front");
				return false;
			}
			return true;
		}))
		{
			return false;
		}
		if (bLight || bComponent)
		{
			if (!ReadOptionalSignedInt(Params, TEXT("renderer_visibility"), OutPatch.bRendererVisibility, OutPatch.RendererVisibility, OutCode, OutError))
			{
				return false;
			}
		}
		if (bLight)
		{
			if (!ReadBoolField(Params, TEXT("inverse_squared_falloff"), OutPatch.bInverseSquared, OutPatch.bInverseSquaredValue, OutCode, OutError)
				|| !ReadBoolField(Params, TEXT("affects_translucency"), OutPatch.bAffectsTranslucency, OutPatch.bAffectsTranslucencyValue, OutCode, OutError)
				|| !ReadBoolField(Params, TEXT("alpha_scales_brightness"), OutPatch.bAlphaScales, OutPatch.bAlphaScalesValue, OutCode, OutError)
				|| !ReadNonNegativeFloat(Params, TEXT("radius_scale"), OutPatch.bRadiusScale, OutPatch.RadiusScale, OutCode, OutError)
				|| !ReadNonNegativeFloat(Params, TEXT("default_exponent"), OutPatch.bDefaultExponent, OutPatch.DefaultExponent, OutCode, OutError))
			{
				return false;
			}
			TArray<float> ColorAdd;
			if (!ReadVectorField(Params, TEXT("color_add"), {TEXT("x"), TEXT("y"), TEXT("z")}, OutPatch.bColorAdd, ColorAdd, OutCode, OutError))
			{
				return false;
			}
			if (OutPatch.bColorAdd)
			{
				OutPatch.ColorAdd = FVector(ColorAdd[0], ColorAdd[1], ColorAdd[2]);
			}
		}
		if (bComponent)
		{
			FString ClassPath;
			if (!ReadOptionalString(Params, TEXT("component_class"), OutPatch.bComponentClass, ClassPath, OutCode, OutError))
			{
				return false;
			}
			if (OutPatch.bComponentClass)
			{
				if (ClassPath.IsEmpty())
				{
					OutCode = TEXT("InvalidRequest");
					OutError = TEXT("component_class must not be empty");
					return false;
				}
				UClass* Class = LoadObject<UClass>(nullptr, *ClassPath);
				if (!Class)
				{
					Class = FindObject<UClass>(ANY_PACKAGE, *ClassPath);
				}
				if (!Class || !Class->IsChildOf(USceneComponent::StaticClass()) || Class->HasAnyClassFlags(CLASS_Abstract))
				{
					OutCode = TEXT("InvalidRequest");
					OutError = FString::Printf(TEXT("component_class '%s' must be a non-abstract Scene Component"), *ClassPath);
					return false;
				}
				OutPatch.ComponentClass = Class;
			}
			int32 CountLimit = 0;
			if (!ReadIndex(Params, TEXT("component_count_limit"), false, CountLimit, OutPatch.bComponentCount, OutCode, OutError))
			{
				return false;
			}
			if (OutPatch.bComponentCount && CountLimit < 1)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("component_count_limit must be at least 1");
				return false;
			}
			if (OutPatch.bComponentCount)
			{
				OutPatch.ComponentCount = CountLimit;
			}
			if (!ReadBoolField(Params, TEXT("assign_on_particle_id"), OutPatch.bAssignOnId, OutPatch.bAssignOnIdValue, OutCode, OutError)
				|| !ReadBoolField(Params, TEXT("only_create_on_spawn"), OutPatch.bOnlyCreateOnSpawn, OutPatch.bOnlyCreateOnSpawnValue, OutCode, OutError)
				|| !ReadBoolField(Params, TEXT("visualize_components"), OutPatch.bVisualize, OutPatch.bVisualizeValue, OutCode, OutError))
			{
				return false;
			}
		}
		if (bRequireAny && !OutPatch.HasAny())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("at least one renderer property is required");
			return false;
		}
		return true;
	}

void ApplyRendererPatch(UNiagaraRendererProperties* Renderer, const RendererPatch& Patch){
		Renderer->Modify();
		if (UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
		{
			if (Patch.bMaterial)
			{
				Sprite->Material = Patch.Material;
			}
			if (Patch.bAlignment)
			{
				Sprite->Alignment = Patch.Alignment;
			}
			if (Patch.bSpriteFacing)
			{
				Sprite->FacingMode = Patch.SpriteFacing;
			}
			if (Patch.bSort)
			{
				Sprite->SortMode = Patch.SortMode;
			}
			if (Patch.bSubImageSize)
			{
				Sprite->SubImageSize = Patch.SubImageSize;
			}
			if (Patch.bSubImageBlend)
			{
				Sprite->bSubImageBlend = Patch.bSubImageBlendValue;
			}
			if (Patch.bPivot)
			{
				Sprite->PivotInUVSpace = Patch.Pivot;
			}
			return;
		}
		if (UNiagaraMeshRendererProperties* MeshRenderer = Cast<UNiagaraMeshRendererProperties>(Renderer))
		{
			if (Patch.bMesh || Patch.bScale)
			{
				if (MeshRenderer->Meshes.Num() == 0)
				{
					MeshRenderer->Meshes.AddDefaulted();
				}
				if (Patch.bMesh)
				{
					MeshRenderer->Meshes[0].Mesh = Patch.Mesh;
				}
				if (Patch.bScale)
				{
					MeshRenderer->Meshes[0].Scale = Patch.Scale;
				}
			}
			if (Patch.bMeshFacing)
			{
				MeshRenderer->FacingMode = Patch.MeshFacing;
			}
			if (Patch.bSort)
			{
				MeshRenderer->SortMode = Patch.SortMode;
			}
			if (Patch.bMaterial)
			{
				MeshRenderer->bOverrideMaterials = Patch.Material != nullptr;
				if (MeshRenderer->OverrideMaterials.Num() == 0)
				{
					MeshRenderer->OverrideMaterials.AddDefaulted();
				}
				MeshRenderer->OverrideMaterials[0].ExplicitMat = Patch.Material;
			}
			return;
		}
		if (UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderer))
		{
			if (Patch.bMaterial)
			{
				Ribbon->Material = Patch.Material;
			}
			if (Patch.bRibbonFacing)
			{
				Ribbon->FacingMode = Patch.RibbonFacing;
			}
			if (Patch.bShape)
			{
				Ribbon->Shape = Patch.Shape;
			}
			if (Patch.bDrawDirection)
			{
				Ribbon->DrawDirection = Patch.DrawDirection;
			}
			return;
		}
		if (UNiagaraLightRendererProperties* Light = Cast<UNiagaraLightRendererProperties>(Renderer))
		{
			if (Patch.bInverseSquared)
			{
				Light->bUseInverseSquaredFalloff = Patch.bInverseSquaredValue;
			}
			if (Patch.bAffectsTranslucency)
			{
				Light->bAffectsTranslucency = Patch.bAffectsTranslucencyValue;
			}
			if (Patch.bAlphaScales)
			{
				Light->bAlphaScalesBrightness = Patch.bAlphaScalesValue;
			}
			if (Patch.bRadiusScale)
			{
				Light->RadiusScale = Patch.RadiusScale;
			}
			if (Patch.bDefaultExponent)
			{
				Light->DefaultExponent = Patch.DefaultExponent;
			}
			if (Patch.bColorAdd)
			{
				Light->ColorAdd = Patch.ColorAdd;
			}
			if (Patch.bRendererVisibility)
			{
				Light->RendererVisibility = Patch.RendererVisibility;
			}
			return;
		}
		if (UNiagaraComponentRendererProperties* Component = Cast<UNiagaraComponentRendererProperties>(Renderer))
		{
			if (Patch.bComponentCount)
			{
				Component->ComponentCountLimit = static_cast<uint32>(Patch.ComponentCount);
			}
			if (Patch.bAssignOnId)
			{
				Component->bAssignComponentsOnParticleID = Patch.bAssignOnIdValue;
			}
			if (Patch.bOnlyCreateOnSpawn)
			{
				Component->bOnlyCreateComponentsOnParticleSpawn = Patch.bOnlyCreateOnSpawnValue;
			}
			if (Patch.bVisualize)
			{
				Component->bVisualizeComponents = Patch.bVisualizeValue;
			}
			if (Patch.bRendererVisibility)
			{
				Component->RendererVisibility = Patch.RendererVisibility;
			}
			if (Patch.bComponentClass && Component->ComponentType != Patch.ComponentClass)
			{
				Component->ComponentType = Patch.ComponentClass;
				FProperty* Property = Component->GetClass()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(UNiagaraComponentRendererProperties, ComponentType));
				FPropertyChangedEvent Event(Property);
				Component->PostEditChangeProperty(Event);
			}
		}
	}

bool ComponentPatchAllowed(const UNiagaraComponentRendererProperties* Existing, const RendererPatch& Patch, FString& OutCode, FString& OutError){
		if (!Patch.bOnlyCreateOnSpawn)
		{
			return true;
		}
		const bool bAssign = Patch.bAssignOnId ? Patch.bAssignOnIdValue : (Existing && Existing->bAssignComponentsOnParticleID);
		if (!bAssign)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("only_create_on_spawn is only valid when assign_on_particle_id is true");
			return false;
		}
		return true;
	}

TSharedPtr<FJsonObject> RendererJson(const UNiagaraRendererProperties* Renderer, int32 Index){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		const FString TypeName = RendererTypeName(Renderer);
		Json->SetStringField(TEXT("type"), TypeName);
		if (const UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
		{
			Json->SetStringField(TEXT("material"), AssetPath(Sprite->Material));
			Json->SetStringField(TEXT("alignment"), SpriteAlignmentName(Sprite->Alignment));
			Json->SetStringField(TEXT("facing_mode"), SpriteFacingName(Sprite->FacingMode));
			Json->SetStringField(TEXT("sort_mode"), SortModeName(Sprite->SortMode));
			Json->SetObjectField(TEXT("sub_image_size"), FUnrealMCPUtils::Vector2ToJson(Sprite->SubImageSize));
			Json->SetBoolField(TEXT("sub_image_blend"), Sprite->bSubImageBlend != 0);
			Json->SetObjectField(TEXT("pivot"), FUnrealMCPUtils::Vector2ToJson(Sprite->PivotInUVSpace));
		}
		else if (const UNiagaraMeshRendererProperties* MeshRenderer = Cast<UNiagaraMeshRendererProperties>(Renderer))
		{
			const bool bHasMesh = MeshRenderer->Meshes.Num() > 0;
			Json->SetStringField(TEXT("mesh"), bHasMesh ? AssetPath(MeshRenderer->Meshes[0].Mesh) : FString());
			Json->SetObjectField(TEXT("scale"), FUnrealMCPUtils::VectorToJson(bHasMesh ? MeshRenderer->Meshes[0].Scale : FVector::OneVector));
			Json->SetStringField(TEXT("facing_mode"), MeshFacingName(MeshRenderer->FacingMode));
			Json->SetStringField(TEXT("sort_mode"), SortModeName(MeshRenderer->SortMode));
			const UMaterialInterface* Material = (MeshRenderer->bOverrideMaterials && MeshRenderer->OverrideMaterials.Num() > 0)
				? MeshRenderer->OverrideMaterials[0].ExplicitMat
				: nullptr;
			Json->SetStringField(TEXT("material"), AssetPath(Material));
		}
		else if (const UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderer))
		{
			Json->SetStringField(TEXT("material"), AssetPath(Ribbon->Material));
			Json->SetStringField(TEXT("facing_mode"), RibbonFacingName(Ribbon->FacingMode));
			Json->SetStringField(TEXT("shape"), RibbonShapeName(Ribbon->Shape));
			Json->SetStringField(TEXT("draw_direction"), DrawDirectionName(Ribbon->DrawDirection));
		}
		else if (const UNiagaraLightRendererProperties* Light = Cast<UNiagaraLightRendererProperties>(Renderer))
		{
			Json->SetBoolField(TEXT("inverse_squared_falloff"), Light->bUseInverseSquaredFalloff != 0);
			Json->SetBoolField(TEXT("affects_translucency"), Light->bAffectsTranslucency != 0);
			Json->SetBoolField(TEXT("alpha_scales_brightness"), Light->bAlphaScalesBrightness != 0);
			Json->SetNumberField(TEXT("radius_scale"), Light->RadiusScale);
			Json->SetNumberField(TEXT("default_exponent"), Light->DefaultExponent);
			Json->SetObjectField(TEXT("color_add"), FUnrealMCPUtils::VectorToJson(Light->ColorAdd));
			Json->SetNumberField(TEXT("renderer_visibility"), Light->RendererVisibility);
		}
		else if (const UNiagaraComponentRendererProperties* Component = Cast<UNiagaraComponentRendererProperties>(Renderer))
		{
			Json->SetStringField(TEXT("component_class"), Component->ComponentType ? Component->ComponentType->GetPathName() : FString());
			Json->SetNumberField(TEXT("component_count_limit"), Component->ComponentCountLimit);
			Json->SetBoolField(TEXT("assign_on_particle_id"), Component->bAssignComponentsOnParticleID);
			Json->SetBoolField(TEXT("only_create_on_spawn"), Component->bOnlyCreateComponentsOnParticleSpawn);
			Json->SetBoolField(TEXT("visualize_components"), Component->bVisualizeComponents);
			Json->SetNumberField(TEXT("renderer_visibility"), Component->RendererVisibility);
		}
		return Json;
	}

TSharedPtr<FJsonObject> EmitterSelector(const TSharedPtr<FJsonObject>& Params){
		TSharedPtr<FJsonObject> Selector = MakeShared<FJsonObject>();
		Selector->SetStringField(TEXT("path"), FUnrealMCPUtils::GetStringParam(Params, TEXT("path")));
		if (Params->HasField(TEXT("id")))
		{
			Selector->SetField(TEXT("id"), Params->TryGetField(TEXT("id")));
		}
		const FString EmitterName = FUnrealMCPUtils::GetStringParam(Params, TEXT("emitter_name"));
		if (!EmitterName.IsEmpty())
		{
			Selector->SetStringField(TEXT("name"), EmitterName);
		}
		return Selector;
	}

bool BindInput(
		UNiagaraEmitter* Emitter,
		UNiagaraScript* Script,
		UNiagaraNodeFunctionCall& ModuleNode,
		const FString& RequestedName,
		BoundInput& Out,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates){
		FString ParentName = RequestedName;
		FString ChildName;
		int32 Dot = INDEX_NONE;
		if (RequestedName.FindChar(TEXT('.'), Dot))
		{
			ParentName = RequestedName.Left(Dot);
			ChildName = RequestedName.Mid(Dot + 1);
			if (ParentName.IsEmpty() || ChildName.IsEmpty())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("name must be an input or Input.Child");
				return false;
			}
		}
		TArray<ResolvedInput> Inputs;
		CollectInputs(Emitter, Script, ModuleNode, Inputs);
		int32 Index = INDEX_NONE;
		if (!FindResolvedInput(Inputs, ParentName, Index, OutCode, OutError, OutCandidates))
		{
			if (!ChildName.IsEmpty())
			{
				TArray<FString> Names;
				Names.Reserve(Inputs.Num());
				for (const ResolvedInput& Input : Inputs)
				{
					Names.Add(Input.Name);
				}
				OutError = FString::Printf(TEXT("Input '%s' was not found"), *RequestedName)
					+ FUnrealMCPUtils::SuggestNames(Names, RequestedName);
				if (OutCandidates)
				{
					*OutCandidates = FUnrealMCPUtils::SuggestNameMatches(Names, RequestedName);
				}
			}
			return false;
		}
		if (ChildName.IsEmpty())
		{
			Out.Node = &ModuleNode;
			Out.Input = Inputs[Index];
			Out.Name = ParentName;
			return true;
		}
		const FNiagaraParameterHandle Aliased = AliasedInputHandle(ModuleNode, Inputs[Index].DefaultPin ? FNiagaraParameterHandle(Inputs[Index].DefaultPin->PinName) : FNiagaraParameterHandle(*ParentName));
		UEdGraphPin* OverridePin = FindOverridePin(ModuleNode, Aliased);
		if (ClassifyInputMode(Inputs[Index].DefaultPin, OverridePin, Inputs[Index].Type) != InputMode::Dynamic)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Input '%s' is not a dynamic input"), *ParentName);
			return false;
		}
		UNiagaraNodeFunctionCall* ChildNode = LinkedFunctionCall(Inputs[Index].DefaultPin, OverridePin);
		if (!ChildNode)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Input '%s' has no dynamic input"), *ParentName);
			return false;
		}
		TArray<ResolvedInput> ChildInputs;
		CollectInputs(Emitter, Script, *ChildNode, ChildInputs);
		int32 ChildIndex = INDEX_NONE;
		if (!FindResolvedInput(ChildInputs, ChildName, ChildIndex, OutCode, OutError))
		{
			OutCode = TEXT("InputNotFound");
			OutError = FString::Printf(TEXT("Input '%s' was not found"), *RequestedName);
			return false;
		}
		Out.Node = ChildNode;
		Out.Input = ChildInputs[ChildIndex];
		Out.Name = RequestedName;
		return true;
	}

void ClearOverrideValue(UEdGraphPin* Pin, UEdGraph* Graph){
		if (!Pin || !Graph)
		{
			return;
		}
		TArray<UEdGraphNode*> LinkedNodes;
		for (UEdGraphPin* Linked : Pin->LinkedTo)
		{
			if (Linked && Linked->GetOwningNode())
			{
				LinkedNodes.Add(Linked->GetOwningNode());
			}
		}
		Pin->BreakAllPinLinks();
		for (UEdGraphNode* Node : LinkedNodes)
		{
			bool bStillLinked = false;
			for (UEdGraphPin* NodePin : Node->Pins)
			{
				if (NodePin && NodePin->LinkedTo.Num() > 0)
				{
					bStillLinked = true;
					break;
				}
			}
			if (!bStillLinked && Node->GetClass()->GetName() != TEXT("NiagaraNodeOutput"))
			{
				Graph->RemoveNode(Node);
			}
		}
	}

UEdGraphPin* PrepareOverridePin(UNiagaraNodeFunctionCall& Node, const ResolvedInput& Input, UEdGraph* Graph){
		const FNiagaraParameterHandle Aliased = AliasedInputHandle(
			Node,
			Input.DefaultPin ? FNiagaraParameterHandle(Input.DefaultPin->PinName) : FNiagaraParameterHandle(*Input.Name));
		UEdGraphPin* Pin = GetOrCreateOverridePin(Node, Aliased, Input.Type);
		if (Pin)
		{
			ClearOverrideValue(Pin, Graph);
		}
		return Pin;
	}

void AddScriptStage(const TSharedPtr<FJsonObject>& Payload, UNiagaraEmitter* Emitter, UNiagaraScript* Script, const FString& StageName){
		Payload->SetStringField(TEXT("stage"), StageName);
		if (!Emitter || !Script)
		{
			return;
		}
		if (StageName == TEXT("event"))
		{
			const TArray<FNiagaraEventScriptProperties>& Handlers = Emitter->GetEventHandlers();
			for (int32 Index = 0; Index < Handlers.Num(); ++Index)
			{
				if (Handlers[Index].Script == Script)
				{
					Payload->SetNumberField(TEXT("event"), Index);
					Payload->SetStringField(TEXT("event_id"), Script->GetUsageId().ToString());
					return;
				}
			}
		}
		else if (StageName == TEXT("simulation_stage"))
		{
			const TArray<UNiagaraSimulationStageBase*>& Stages = Emitter->GetSimulationStages();
			for (int32 Index = 0; Index < Stages.Num(); ++Index)
			{
				if (Stages[Index] && Stages[Index]->Script == Script)
				{
					Payload->SetNumberField(TEXT("simulation_stage"), Index);
					Payload->SetStringField(TEXT("simulation_stage_id"), MergeId(Stages[Index]).ToString());
					return;
				}
			}
		}
	}

bool ValidateLink(const EmitterTarget& Target, const FString& Parameter, const FNiagaraTypeDefinition& Type, FString& OutCode, FString& OutError){
		if (Parameter.IsEmpty() || !Parameter.Contains(TEXT(".")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("parameter must include a namespace");
			return false;
		}
		const bool bAllowed = Parameter.StartsWith(TEXT("User."))
			|| Parameter.StartsWith(TEXT("Particles."))
			|| Parameter.StartsWith(TEXT("Emitter."))
			|| Parameter.StartsWith(TEXT("System."))
			|| Parameter.StartsWith(TEXT("Engine."));
		if (!bAllowed || Parameter.EndsWith(TEXT(".")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("parameter namespace must be User, Particles, Emitter, System, or Engine");
			return false;
		}
		if (!Parameter.StartsWith(TEXT("User.")))
		{
			return true;
		}
		if (!Target.System)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("User parameters are only available on a Niagara System");
			return false;
		}
		const FString ShortName = Parameter.RightChop(5);
		FNiagaraVariable Existing;
		if (!FindUserParameterCopy(Target.System->GetExposedParameters(), ShortName, Existing))
		{
			OutCode = TEXT("ParameterNotFound");
			OutError = ParameterNotFoundMessage(ShortName, Target.System->GetExposedParameters());
			return false;
		}
		if (Existing.GetType() != Type)
		{
			OutCode = TEXT("TypeMismatch");
			OutError = FString::Printf(TEXT("Parameter '%s' does not match the input"), *ShortName);
			return false;
		}
		return true;
	}

bool DynamicScriptMatches(UNiagaraScript* Script, const FNiagaraTypeDefinition& Type, FString& OutCode, FString& OutError){
		if (!Script || Script->GetUsage() != ENiagaraScriptUsage::DynamicInput)
		{
			OutCode = Script ? TEXT("NotNiagaraDynamicInput") : TEXT("InvalidRequest");
			OutError = Script ? FString::Printf(TEXT("Script '%s' is not a dynamic input"), *Script->GetPathName()) : TEXT("script must be an exact asset path");
			return false;
		}
		UNiagaraScriptSource* Source = Cast<UNiagaraScriptSource>(Script->GetLatestSource());
		UNiagaraGraph* Graph = Source ? Source->NodeGraph : nullptr;
		if (!Graph)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("Dynamic input script has no graph");
			return false;
		}
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			const UNiagaraNodeOutput* Output = Cast<UNiagaraNodeOutput>(Node);
			if (!Output || Output->GetUsage() != ENiagaraScriptUsage::DynamicInput)
			{
				continue;
			}
			for (const FNiagaraVariable& Variable : Output->GetOutputs())
			{
				if (Variable.GetType() == Type)
				{
					return true;
				}
			}
		}
		OutCode = TEXT("TypeMismatch");
		OutError = TEXT("Dynamic input output does not match the input");
		return false;
	}

bool LinkOverride(UEdGraphPin* OverridePin, const FNiagaraTypeDefinition& Type, const FString& Parameter, FString& OutError){
		UEdGraph* Graph = (OverridePin && OverridePin->GetOwningNode()) ? OverridePin->GetOwningNode()->GetGraph() : nullptr;
		UClass* MapGetClass = LoadObject<UClass>(nullptr, TEXT("/Script/NiagaraEditor.NiagaraNodeParameterMapGet"));
		if (!Graph || !MapGetClass)
		{
			OutError = TEXT("Input could not be linked");
			return false;
		}
		Graph->Modify();
		UEdGraphNode* GetNode = NewObject<UEdGraphNode>(Graph, MapGetClass, NAME_None, RF_Transactional);
		Graph->AddNode(GetNode, false, false);
		GetNode->CreateNewGuid();
		GetNode->PostPlacedNewNode();
		GetNode->AllocateDefaultPins();
		const UEdGraphSchema_Niagara* Schema = GetDefault<UEdGraphSchema_Niagara>();
		UEdGraphPin* ValuePin = GetNode->CreatePin(EGPD_Output, Schema->TypeDefinitionToPinType(Type), FName(*Parameter));
		if (!ValuePin)
		{
			Graph->RemoveNode(GetNode);
			OutError = TEXT("Input could not be linked");
			return false;
		}
		ValuePin->PinType.PinSubCategory = TEXT("ParameterPin");
		UEdGraphPin* GetInput = ParameterMapInputPin(GetNode);
		UEdGraphPin* OverrideMap = ParameterMapInputPin(OverridePin->GetOwningNode());
		UEdGraphPin* Previous = (OverrideMap && OverrideMap->LinkedTo.Num() == 1) ? OverrideMap->LinkedTo[0] : nullptr;
		if (GetInput && Previous)
		{
			Previous->MakeLinkTo(GetInput);
		}
		ValuePin->MakeLinkTo(OverridePin);
		return true;
	}

bool SetDynamicOverride(UEdGraphPin* OverridePin, UNiagaraScript* DynamicScript, const FNiagaraTypeDefinition& Type, FString& OutError){
		UEdGraph* Graph = (OverridePin && OverridePin->GetOwningNode()) ? OverridePin->GetOwningNode()->GetGraph() : nullptr;
		if (!Graph || !DynamicScript)
		{
			OutError = TEXT("Dynamic input could not be set");
			return false;
		}
		Graph->Modify();
		FGraphNodeCreator<UNiagaraNodeFunctionCall> Creator(*Graph);
		UNiagaraNodeFunctionCall* Created = Creator.CreateNode(false);
		Created->FunctionScript = DynamicScript;
		if (DynamicScript->IsVersioningEnabled())
		{
			Created->SelectedScriptVersion = DynamicScript->GetExposedVersion().VersionGuid;
		}
		Creator.Finalize();
		UEdGraphPin* ValuePin = nullptr;
		for (UEdGraphPin* Pin : Created->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Output && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) == Type)
			{
				ValuePin = Pin;
				break;
			}
		}
		if (!ValuePin)
		{
			Graph->RemoveNode(Created);
			OutError = TEXT("Dynamic input output does not match the input");
			return false;
		}
		UEdGraphPin* CallInput = ParameterMapInputPin(Created);
		UEdGraphPin* OverrideMap = ParameterMapInputPin(OverridePin->GetOwningNode());
		UEdGraphPin* Previous = (OverrideMap && OverrideMap->LinkedTo.Num() == 1) ? OverrideMap->LinkedTo[0] : nullptr;
		if (CallInput && Previous)
		{
			Previous->MakeLinkTo(CallInput);
		}
		ValuePin->MakeLinkTo(OverridePin);
		return true;
	}

void CopyCurves(UNiagaraDataInterface* Source, UNiagaraDataInterface* Dest){
		if (!Source || !Dest || Source->GetClass() != Dest->GetClass())
		{
			return;
		}
		TArray<CurveChannel> From;
		TArray<CurveChannel> To;
		GetCurveChannels(Source, From);
		GetCurveChannels(Dest, To);
		for (int32 Index = 0; Index < From.Num() && Index < To.Num(); ++Index)
		{
			if (From[Index].Curve && To[Index].Curve)
			{
				*To[Index].Curve = *From[Index].Curve;
			}
		}
	}

UNiagaraDataInterface* EnsureDataInterface(UNiagaraNodeFunctionCall& Node, const ResolvedInput& Input, UEdGraph* Graph, UNiagaraDataInterface* CopyFrom){
		const FNiagaraParameterHandle Aliased = AliasedInputHandle(
			Node,
			Input.DefaultPin ? FNiagaraParameterHandle(Input.DefaultPin->PinName) : FNiagaraParameterHandle(*Input.Name));
		UEdGraphPin* ExistingPin = FindOverridePin(Node, Aliased);
		if (UNiagaraDataInterface* Current = LinkedDataInterface(Input.DefaultPin, ExistingPin))
		{
			if (Current->GetClass() == Input.Type.GetClass())
			{
				return Current;
			}
		}
		UEdGraphPin* OverridePin = PrepareOverridePin(Node, Input, Graph);
		if (!OverridePin || !Input.Type.GetClass() || !Graph)
		{
			return nullptr;
		}
		Graph->Modify();
		FGraphNodeCreator<UNiagaraNodeInput> Creator(*Graph);
		UNiagaraNodeInput* InputNode = Creator.CreateNode(false);
		InputNode->Usage = ENiagaraInputNodeUsage::Parameter;
		InputNode->Input.SetType(Input.Type);
		InputNode->Input.SetName(*Aliased.GetParameterHandleString().ToString());
		Creator.Finalize();
		UNiagaraDataInterface* Data = NodeDataInterface(InputNode);
		UEdGraphPin* OutputPin = nullptr;
		for (UEdGraphPin* Pin : InputNode->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Output)
			{
				OutputPin = Pin;
				break;
			}
		}
		if (!Data || !OutputPin)
		{
			Graph->RemoveNode(InputNode);
			return nullptr;
		}
		CopyCurves(CopyFrom, Data);
		OutputPin->MakeLinkTo(OverridePin);
		return Data;
	}

bool ParseCurveWrites(const TSharedPtr<FJsonObject>& Params, TArray<CurveWrite>& OutWrites, FString& OutCode, FString& OutError){
		const TArray<TSharedPtr<FJsonValue>>* Channels = nullptr;
		if (!Params->TryGetArrayField(TEXT("channels"), Channels) || !Channels || Channels->Num() == 0)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("channels must be a non-empty array");
			return false;
		}
		TSet<FString> Seen;
		for (const TSharedPtr<FJsonValue>& Value : *Channels)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Value.IsValid() || !Value->TryGetObject(Object) || !Object || !Object->IsValid())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("channel must be an object");
				return false;
			}
			CurveWrite Write;
			Write.Name = FUnrealMCPUtils::GetStringParam(*Object, TEXT("name"));
			if (Write.Name.IsEmpty())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("channel name is required");
				return false;
			}
			if (Seen.Contains(Write.Name))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Channel '%s' is not unique"), *Write.Name);
				return false;
			}
			Seen.Add(Write.Name);
			if (!FUnrealMCPUtils::ReadRichCurveExtrapolationField(*Object, TEXT("pre"), RCCE_Constant, Write.Pre, OutError)
				|| !FUnrealMCPUtils::ReadRichCurveExtrapolationField(*Object, TEXT("post"), RCCE_Constant, Write.Post, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
			if (!(*Object)->TryGetArrayField(TEXT("keys"), Keys) || !Keys)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Channel '%s' keys must be an array"), *Write.Name);
				return false;
			}
			for (const TSharedPtr<FJsonValue>& KeyValue : *Keys)
			{
				const TSharedPtr<FJsonObject>* KeyObject = nullptr;
				if (!KeyValue.IsValid() || !KeyValue->TryGetObject(KeyObject) || !KeyObject)
				{
					OutCode = TEXT("InvalidRequest");
					OutError = TEXT("key must be an object");
					return false;
				}
				FRichCurveKey Key;
				if (!FUnrealMCPUtils::ParseRichCurveKey(*KeyObject, Key, OutError))
				{
					OutCode = TEXT("InvalidRequest");
					return false;
				}
				for (const FRichCurveKey& Existing : Write.Keys)
				{
					if (FMath::IsNearlyEqual(Existing.Time, Key.Time))
					{
						OutCode = TEXT("InvalidRequest");
						OutError = FString::Printf(TEXT("Channel '%s' has duplicate key times"), *Write.Name);
						return false;
					}
				}
				Write.Keys.Add(Key);
			}
			Write.Keys.Sort([](const FRichCurveKey& A, const FRichCurveKey& B) { return A.Time < B.Time; });
			OutWrites.Add(MoveTemp(Write));
		}
		return true;
	}

bool ApplyCurveWrites(UNiagaraDataInterface* Data, const TArray<CurveWrite>& Writes, FString& OutCode, FString& OutError){
		TArray<CurveChannel> Channels;
		GetCurveChannels(Data, Channels);
		for (const CurveWrite& Write : Writes)
		{
			CurveChannel* Channel = Channels.FindByPredicate([&Write](const CurveChannel& Item)
			{
				return Item.Name && Write.Name == Item.Name;
			});
			if (!Channel || !Channel->Curve)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Channel '%s' was not found"), *Write.Name);
				return false;
			}
		}
		Data->Modify();
		for (const CurveWrite& Write : Writes)
		{
			CurveChannel* Channel = Channels.FindByPredicate([&Write](const CurveChannel& Item)
			{
				return Item.Name && Write.Name == Item.Name;
			});
			Channel->Curve->SetKeys(Write.Keys);
			Channel->Curve->PreInfinityExtrap = Write.Pre;
			Channel->Curve->PostInfinityExtrap = Write.Post;
		}
#if WITH_EDITORONLY_DATA
		if (UNiagaraDataInterfaceCurveBase* Curve = Cast<UNiagaraDataInterfaceCurveBase>(Data))
		{
			Curve->UpdateLUT();
		}
#endif
		return true;
	}

bool ApplyDataAsset(UNiagaraDataInterface* Data, UObject* Asset, const FString& Alias, FString& OutCode, FString& OutError){
		const DataAssetProperty* Property = FindDataAssetProperty(Data ? Data->GetClass() : nullptr, Alias);
		if (!Property)
		{
			TArray<const DataAssetProperty*> Properties;
			FindDataAssetProperties(Data ? Data->GetClass() : nullptr, Properties);
			if (!Alias.IsEmpty() && Properties.Num() > 0)
			{
				TArray<FString> Aliases;
				Aliases.Reserve(Properties.Num());
				for (const DataAssetProperty* Candidate : Properties)
				{
					Aliases.Add(Candidate->Alias);
				}
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("property must be %s"), *FString::Join(Aliases, TEXT(", ")));
				return false;
			}
			OutCode = TEXT("UnsupportedType");
			OutError = Alias.IsEmpty()
				? TEXT("Input data interface cannot be written")
				: FString::Printf(TEXT("Data interface has no asset property '%s'"), *Alias);
			return false;
		}
		Data->Modify();
		if (!WriteAssetProperty(Data, *Property, Asset, OutCode, OutError))
		{
			return false;
		}
		if (UNiagaraDataInterfaceStaticMesh* Mesh = Cast<UNiagaraDataInterfaceStaticMesh>(Data))
		{
			Mesh->PreviewMesh = Cast<UStaticMesh>(Asset);
			Mesh->SourceMode = Asset ? ENDIStaticMesh_SourceMode::DefaultMeshOnly : ENDIStaticMesh_SourceMode::Default;
		}
		return true;
	}

bool LoadTarget(const TSharedPtr<FJsonObject>& Params, EmitterTarget& OutTarget, FUnrealMCPResult& OutError);

bool LoadModuleContext(
		const TSharedPtr<FJsonObject>& Params,
		bool bEmitterName,
		EmitterTarget& OutTarget,
		FString& OutStage,
		int32& OutIndex,
		UNiagaraScript*& OutScript,
		UNiagaraGraph*& OutGraph,
		UNiagaraNodeFunctionCall*& OutModule,
		FUnrealMCPResult& OutError){
		const TSharedPtr<FJsonObject> Selector = bEmitterName ? EmitterSelector(Params) : Params;
		if (!LoadTarget(Selector, OutTarget, OutError))
		{
			return false;
		}
		OutStage = FUnrealMCPUtils::GetStringParam(Params, TEXT("stage"));
		bool bPresent = false;
		FString Code;
		FString Error;
		if (!ReadIndex(Params, TEXT("index"), true, OutIndex, bPresent, Code, Error))
		{
			OutError = FUnrealMCPResult::Error(Code, Error);
			return false;
		}
		UNiagaraNodeOutput* Output = nullptr;
		TArray<UNiagaraNodeFunctionCall*> Modules;
		if (!RequireStage(OutTarget.Emitter, OutStage, Params, OutScript, OutGraph, Output, Modules, Code, Error))
		{
			OutError = FUnrealMCPResult::Error(Code, Error);
			return false;
		}
		if (!Modules.IsValidIndex(OutIndex) || !Modules[OutIndex])
		{
			OutError = IndexNotFoundError(
				TEXT("ModuleNotFound"), TEXT("module"), TEXT("module_count"), OutIndex, Modules.Num());
			return false;
		}
		OutModule = Modules[OutIndex];
		return true;
	}

FUnrealMCPResult IndexNotFoundError(
	const TCHAR* Code,
	const TCHAR* Kind,
	const TCHAR* CountField,
	int32 Index,
	int32 Count)
{
	TArray<FString> Candidates;
	for (int32 Candidate = 0; Candidate < Count && Candidates.Num() < 5; ++Candidate)
	{
		Candidates.Add(FString::FromInt(Candidate));
	}
	TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(Kind, FString::FromInt(Index), Candidates);
	Details->SetNumberField(TEXT("requested_index"), Index);
	Details->SetNumberField(CountField, Count);
	FString Label(Code);
	Label.RemoveFromEnd(TEXT("NotFound"));
	return FUnrealMCPResult::Error(
		Code,
		FString::Printf(TEXT("%s %d was not found (%s %d)"), *Label, Index, CountField, Count),
		Details);
}

bool ResetScriptGraph(UNiagaraGraph* Graph, ENiagaraScriptUsage Usage, const FGuid& UsageId, FString& OutError){
		if (!Graph)
		{
			OutError = TEXT("Emitter graph is missing");
			return false;
		}
		Graph->Modify();
		FGraphNodeCreator<UNiagaraNodeOutput> OutputCreator(*Graph);
		UNiagaraNodeOutput* OutputNode = OutputCreator.CreateNode(false);
		OutputNode->SetUsage(Usage);
		OutputNode->SetUsageId(UsageId);
		OutputNode->Outputs.Add(FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("Out")));
		OutputCreator.Finalize();

		FGraphNodeCreator<UNiagaraNodeInput> InputCreator(*Graph);
		UNiagaraNodeInput* InputNode = InputCreator.CreateNode(false);
		InputNode->Usage = ENiagaraInputNodeUsage::Parameter;
		InputNode->Input = FNiagaraVariable(FNiagaraTypeDefinition::GetParameterMapDef(), TEXT("InputMap"));
		InputCreator.Finalize();

		UEdGraphPin* OutputIn = ParameterMapInputPin(OutputNode);
		UEdGraphPin* InputOut = ParameterMapOutputPin(InputNode);
		if (!OutputIn || !InputOut)
		{
			OutError = TEXT("Failed to create script graph");
			return false;
		}
		InputOut->MakeLinkTo(OutputIn);
		return true;
	}

void RemoveScriptGraph(UNiagaraGraph* Graph, ENiagaraScriptUsage Usage, const FGuid& UsageId){
		if (!Graph)
		{
			return;
		}
		UNiagaraNodeOutput* Output = nullptr;
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			UNiagaraNodeOutput* Candidate = Cast<UNiagaraNodeOutput>(Node);
			if (Candidate && Candidate->GetUsage() == Usage && Candidate->GetUsageId() == UsageId)
			{
				Output = Candidate;
				break;
			}
		}
		if (!Output)
		{
			return;
		}
		TArray<UEdGraphNode*> Chain;
		UEdGraphNode* Current = Output;
		while (Current && !Chain.Contains(Current))
		{
			Chain.Add(Current);
			UEdGraphPin* InputPin = ParameterMapInputPin(Current);
			if (!InputPin || InputPin->LinkedTo.Num() != 1 || !InputPin->LinkedTo[0])
			{
				break;
			}
			Current = InputPin->LinkedTo[0]->GetOwningNode();
		}
		Graph->Modify();
		for (UEdGraphNode* Node : Chain)
		{
			TArray<UEdGraphPin*> Pins = Node->Pins;
			for (UEdGraphPin* Pin : Pins)
			{
				if (Pin && Pin->Direction == EGPD_Input && UEdGraphSchema_Niagara::PinToTypeDefinition(Pin) != FNiagaraTypeDefinition::GetParameterMapDef())
				{
					ClearOverrideValue(Pin, Graph);
				}
			}
		}
		for (UEdGraphNode* Node : Chain)
		{
			if (Node)
			{
				Node->BreakAllNodeLinks();
				Graph->RemoveNode(Node);
			}
		}
	}

UNiagaraGraph* EmitterGraph(UNiagaraEmitter* Emitter){
		UNiagaraScriptSource* Source = Emitter ? Cast<UNiagaraScriptSource>(Emitter->GraphSource) : nullptr;
		return Source ? Source->NodeGraph : nullptr;
	}

const TCHAR* ExecutionModeName(EScriptExecutionMode Mode){
		switch (Mode)
		{
		case EScriptExecutionMode::SpawnedParticles:
			return TEXT("spawned_particles");
		case EScriptExecutionMode::SingleParticle:
			return TEXT("single_particle");
		default:
			return TEXT("every_particle");
		}
	}

TSharedPtr<FJsonObject> EventJson(const FNiagaraEventScriptProperties& Event, int32 Index){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetStringField(TEXT("id"), Event.Script ? Event.Script->GetUsageId().ToString() : FString());
		Json->SetStringField(TEXT("source_emitter"), Event.SourceEmitterID.IsValid() ? Event.SourceEmitterID.ToString() : FString());
		Json->SetStringField(TEXT("source_event"), Event.SourceEventName.ToString());
		Json->SetStringField(TEXT("execution_mode"), ExecutionModeName(Event.ExecutionMode));
		Json->SetNumberField(TEXT("spawn_number"), Event.SpawnNumber);
		Json->SetNumberField(TEXT("max_events_per_frame"), Event.MaxEventsPerFrame);
		Json->SetBoolField(TEXT("random_spawn"), Event.bRandomSpawnNumber);
		Json->SetNumberField(TEXT("min_spawn_number"), Event.MinSpawnNumber);
		return Json;
	}

bool ParseSourceEmitter(
		const EmitterTarget& Target,
		const FString& Text,
		FGuid& OutId,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates){
		if (Text.IsEmpty())
		{
			OutId.Invalidate();
			return true;
		}
		if (FGuid::Parse(Text, OutId))
		{
			return true;
		}
		if (Target.System)
		{
			TSharedPtr<FJsonObject> Selector = MakeShared<FJsonObject>();
			Selector->SetStringField(TEXT("name"), Text);
			const EmitterRef Found = FindEmitter(Target.System, Selector);
			if (Found.Index == INDEX_NONE)
			{
				OutCode = Found.Code.IsEmpty() ? TEXT("InvalidRequest") : Found.Code;
				OutError = Found.Error.IsEmpty() ? TEXT("source_emitter must be empty, a guid, or an emitter name") : Found.Error;
				if (OutCandidates && Target.System)
				{
					TArray<FString> Names;
					for (const FNiagaraEmitterHandle& Handle : Target.System->GetEmitterHandles())
					{
						Names.Add(Handle.GetName().ToString());
					}
					*OutCandidates = FUnrealMCPUtils::SuggestNameMatches(Names, Text);
				}
				return false;
			}
			OutId = Target.System->GetEmitterHandle(Found.Index).GetId();
			return true;
		}
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("source_emitter must be empty or a guid");
		return false;
	}

bool ReadOptionalBool(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, bool& OutValue, FString& OutCode, FString& OutError){
		bPresent = Params->HasField(Key);
		if (!bPresent)
		{
			return true;
		}
		if (!Params->TryGetBoolField(Key, OutValue))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be a bool"), Key);
			return false;
		}
		return true;
	}

bool ParseEventPatch(
		const EmitterTarget& Target,
		const TSharedPtr<FJsonObject>& Params,
		EventPatch& OutPatch,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates){
		if (Params->HasField(TEXT("source_emitter")))
		{
			OutPatch.bSourceEmitter = true;
			if (!ParseSourceEmitter(Target, FUnrealMCPUtils::GetStringParam(Params, TEXT("source_emitter")), OutPatch.SourceEmitter, OutCode, OutError, OutCandidates))
			{
				return false;
			}
		}
		if (Params->HasField(TEXT("source_event")))
		{
			OutPatch.SourceEvent = FUnrealMCPUtils::GetStringParam(Params, TEXT("source_event"));
			if (OutPatch.SourceEvent.IsEmpty())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("source_event must not be empty");
				return false;
			}
			OutPatch.bSourceEvent = true;
		}
		if (Params->HasField(TEXT("execution_mode")))
		{
			const FString Mode = FUnrealMCPUtils::GetStringParam(Params, TEXT("execution_mode"));
			if (Mode == TEXT("every_particle"))
			{
				OutPatch.Execution = EScriptExecutionMode::EveryParticle;
			}
			else if (Mode == TEXT("spawned_particles"))
			{
				OutPatch.Execution = EScriptExecutionMode::SpawnedParticles;
			}
			else
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("execution_mode must be every_particle or spawned_particles");
				return false;
			}
			OutPatch.bExecution = true;
		}
		if (!ReadIndex(Params, TEXT("spawn_number"), false, OutPatch.SpawnNumber, OutPatch.bSpawn, OutCode, OutError)
			|| !ReadIndex(Params, TEXT("max_events_per_frame"), false, OutPatch.MaxEvents, OutPatch.bMax, OutCode, OutError)
			|| !ReadIndex(Params, TEXT("min_spawn_number"), false, OutPatch.MinSpawn, OutPatch.bMin, OutCode, OutError)
			|| !ReadOptionalBool(Params, TEXT("random_spawn"), OutPatch.bRandom, OutPatch.bRandomValue, OutCode, OutError))
		{
			return false;
		}
		return true;
	}

void ApplyEventPatch(FNiagaraEventScriptProperties& Event, const EventPatch& Patch){
		if (Patch.bSourceEmitter)
		{
			Event.SourceEmitterID = Patch.SourceEmitter;
		}
		if (Patch.bSourceEvent)
		{
			Event.SourceEventName = FName(*Patch.SourceEvent);
		}
		if (Patch.bExecution)
		{
			Event.ExecutionMode = Patch.Execution;
		}
		if (Patch.bSpawn)
		{
			Event.SpawnNumber = static_cast<uint32>(Patch.SpawnNumber);
		}
		if (Patch.bMax)
		{
			Event.MaxEventsPerFrame = static_cast<uint32>(Patch.MaxEvents);
		}
		if (Patch.bRandom)
		{
			Event.bRandomSpawnNumber = Patch.bRandomValue;
		}
		if (Patch.bMin)
		{
			Event.MinSpawnNumber = static_cast<uint32>(Patch.MinSpawn);
		}
	}

const TCHAR* IterationSourceName(ENiagaraIterationSource Source){
		return Source == ENiagaraIterationSource::DataInterface ? TEXT("data_interface") : TEXT("particles");
	}

TSharedPtr<FJsonObject> SimulationStageJson(UNiagaraSimulationStageBase* Stage, int32 Index){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("index"), Index);
		Json->SetStringField(TEXT("id"), Stage ? MergeId(Stage).ToString() : FString());
		Json->SetStringField(TEXT("name"), Stage ? Stage->SimulationStageName.ToString() : FString());
		Json->SetBoolField(TEXT("enabled"), Stage && Stage->bEnabled);
		if (const UNiagaraSimulationStageGeneric* Generic = Cast<UNiagaraSimulationStageGeneric>(Stage))
		{
			Json->SetStringField(TEXT("iteration_source"), IterationSourceName(Generic->IterationSource));
			Json->SetNumberField(TEXT("iterations"), Generic->Iterations);
			Json->SetBoolField(TEXT("spawn_only"), Generic->bSpawnOnly != 0);
			Json->SetStringField(TEXT("data_interface"), Generic->DataInterface.BoundVariable.GetName().IsNone() ? FString() : Generic->DataInterface.BoundVariable.GetName().ToString());
		}
		return Json;
	}

bool ParseStagePatch(const TSharedPtr<FJsonObject>& Params, StagePatch& OutPatch, FString& OutCode, FString& OutError){
		if (Params->HasField(TEXT("name")))
		{
			OutPatch.Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
			if (OutPatch.Name.IsEmpty())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("name must not be empty");
				return false;
			}
			OutPatch.bName = true;
		}
		if (!ReadOptionalBool(Params, TEXT("enabled"), OutPatch.bEnabled, OutPatch.bEnabledValue, OutCode, OutError))
		{
			return false;
		}
		if (Params->HasField(TEXT("iteration_source")))
		{
			const FString Source = FUnrealMCPUtils::GetStringParam(Params, TEXT("iteration_source"));
			if (Source == TEXT("particles"))
			{
				OutPatch.Iteration = ENiagaraIterationSource::Particles;
			}
			else if (Source == TEXT("data_interface"))
			{
				OutPatch.Iteration = ENiagaraIterationSource::DataInterface;
			}
			else
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("iteration_source must be particles or data_interface");
				return false;
			}
			OutPatch.bIteration = true;
		}
		if (!ReadIndex(Params, TEXT("iterations"), false, OutPatch.Iterations, OutPatch.bIterations, OutCode, OutError)
			|| !ReadOptionalBool(Params, TEXT("spawn_only"), OutPatch.bSpawnOnly, OutPatch.bSpawnOnlyValue, OutCode, OutError))
		{
			return false;
		}
		if (OutPatch.bIterations && OutPatch.Iterations < 1)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("iterations must be at least 1");
			return false;
		}
		if (Params->HasField(TEXT("data_interface")))
		{
			OutPatch.DataInterface = FUnrealMCPUtils::GetStringParam(Params, TEXT("data_interface"));
			if (OutPatch.DataInterface.IsEmpty())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("data_interface must not be empty");
				return false;
			}
			OutPatch.bData = true;
		}
		return true;
	}

bool FindDataInterfaceVariable(UNiagaraEmitter* Emitter, const FString& Name, FNiagaraVariable& OutVariable, FString& OutCode, FString& OutError){
		UNiagaraGraph* Graph = EmitterGraph(Emitter);
		int32 Count = 0;
		if (Graph)
		{
			ForEachObjectWithOuter(Graph, [&OutVariable, &Count, &Name](UObject* Object)
			{
				if (!Object || Object->GetClass()->GetName() != TEXT("NiagaraScriptVariable"))
				{
					return;
				}
				const FStructProperty* Property = CastField<FStructProperty>(Object->GetClass()->FindPropertyByName(TEXT("Variable")));
				const FNiagaraVariable* Variable = (Property && Property->Struct == FNiagaraVariable::StaticStruct())
					? Property->ContainerPtrToValuePtr<FNiagaraVariable>(Object)
					: nullptr;
				if (Variable && Variable->GetType().IsDataInterface() && Variable->GetName().ToString() == Name)
				{
					OutVariable = *Variable;
					++Count;
				}
			});
		}
		if (Count == 0 && Graph)
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				UNiagaraNodeInput* InputNode = Cast<UNiagaraNodeInput>(Node);
				if (!InputNode || !InputNode->Input.GetType().IsDataInterface())
				{
					continue;
				}
				if (InputNode->Input.GetName().ToString() == Name)
				{
					OutVariable = InputNode->Input;
					++Count;
				}
			}
		}
		if (Count == 0)
		{
			OutCode = TEXT("ParameterNotFound");
			OutError = FString::Printf(TEXT("Data interface '%s' was not found"), *Name);
			return false;
		}
		if (Count > 1)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Data interface '%s' is not unique"), *Name);
			return false;
		}
		return true;
	}

bool ApplyStagePatch(UNiagaraEmitter* Emitter, UNiagaraSimulationStageBase* Stage, const StagePatch& Patch, FString& OutCode, FString& OutError){
		UNiagaraSimulationStageGeneric* Generic = Cast<UNiagaraSimulationStageGeneric>(Stage);
		if ((Patch.bIteration || Patch.bIterations || Patch.bSpawnOnly || Patch.bData) && !Generic)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("Simulation stage cannot be edited");
			return false;
		}
		const ENiagaraIterationSource Iteration = Patch.bIteration ? Patch.Iteration : (Generic ? Generic->IterationSource : ENiagaraIterationSource::Particles);
		if (Patch.bData && Iteration != ENiagaraIterationSource::DataInterface)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("data_interface is only valid when iteration_source is data_interface");
			return false;
		}
		if (Patch.bSpawnOnly && Iteration != ENiagaraIterationSource::DataInterface)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("spawn_only is only valid when iteration_source is data_interface");
			return false;
		}
		if (Iteration == ENiagaraIterationSource::DataInterface && Patch.bIteration && !Patch.bData
			&& Generic && Generic->DataInterface.BoundVariable.GetName().IsNone())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("data_interface is required when iteration_source is data_interface");
			return false;
		}
		FNiagaraVariable DataVariable;
		if (Patch.bData && !FindDataInterfaceVariable(Emitter, Patch.DataInterface, DataVariable, OutCode, OutError))
		{
			return false;
		}
		Stage->Modify();
		if (Patch.bName)
		{
			Stage->SimulationStageName = FName(*Patch.Name);
		}
		if (Patch.bEnabled)
		{
			Stage->SetEnabled(Patch.bEnabledValue);
		}
		if (!Generic)
		{
			return true;
		}
		Generic->Modify();
		if (Patch.bIteration)
		{
			Generic->IterationSource = Patch.Iteration;
		}
		if (Patch.bIterations)
		{
			Generic->Iterations = Patch.Iterations;
		}
		if (Patch.bSpawnOnly)
		{
			Generic->bSpawnOnly = Patch.bSpawnOnlyValue;
		}
		if (Patch.bData)
		{
			Generic->DataInterface.BoundVariable = DataVariable;
		}
		return true;
	}

FString BindingAttribute(const FNiagaraVariableAttributeBinding& Binding){
		const FName Name = Binding.GetParamMapBindableVariable().GetName();
		return Name.IsNone() ? FString() : Name.ToString();
	}

TSharedPtr<FJsonObject> BindingJson(const FString& Name, const FString& Attribute){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Name);
		Json->SetStringField(TEXT("attribute"), Attribute);
		return Json;
	}

void AddBinding(TArray<TSharedPtr<FJsonValue>>& OutBindings, const TCHAR* Name, const FNiagaraVariableAttributeBinding& Binding){
		OutBindings.Add(MakeShared<FJsonValueObject>(BindingJson(Name, BindingAttribute(Binding))));
	}

FNiagaraVariableAttributeBinding* NamedBinding(UNiagaraRendererProperties* Renderer, const FString& Name){
		if (UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
		{
			if (Name == TEXT("position")) return &Sprite->PositionBinding;
			if (Name == TEXT("color")) return &Sprite->ColorBinding;
			if (Name == TEXT("velocity")) return &Sprite->VelocityBinding;
			if (Name == TEXT("sprite_rotation")) return &Sprite->SpriteRotationBinding;
			if (Name == TEXT("sprite_size")) return &Sprite->SpriteSizeBinding;
			if (Name == TEXT("sprite_facing")) return &Sprite->SpriteFacingBinding;
			if (Name == TEXT("sprite_alignment")) return &Sprite->SpriteAlignmentBinding;
			if (Name == TEXT("sub_image_index")) return &Sprite->SubImageIndexBinding;
			if (Name == TEXT("dynamic_material")) return &Sprite->DynamicMaterialBinding;
			if (Name == TEXT("dynamic_material_1")) return &Sprite->DynamicMaterial1Binding;
			if (Name == TEXT("dynamic_material_2")) return &Sprite->DynamicMaterial2Binding;
			if (Name == TEXT("dynamic_material_3")) return &Sprite->DynamicMaterial3Binding;
			if (Name == TEXT("camera_offset")) return &Sprite->CameraOffsetBinding;
			if (Name == TEXT("uv_scale")) return &Sprite->UVScaleBinding;
			if (Name == TEXT("pivot_offset")) return &Sprite->PivotOffsetBinding;
			if (Name == TEXT("material_random")) return &Sprite->MaterialRandomBinding;
			if (Name == TEXT("custom_sorting")) return &Sprite->CustomSortingBinding;
			if (Name == TEXT("normalized_age")) return &Sprite->NormalizedAgeBinding;
			if (Name == TEXT("renderer_visibility")) return &Sprite->RendererVisibilityTagBinding;
		}
		else if (UNiagaraMeshRendererProperties* Mesh = Cast<UNiagaraMeshRendererProperties>(Renderer))
		{
			if (Name == TEXT("position")) return &Mesh->PositionBinding;
			if (Name == TEXT("color")) return &Mesh->ColorBinding;
			if (Name == TEXT("velocity")) return &Mesh->VelocityBinding;
			if (Name == TEXT("mesh_orientation")) return &Mesh->MeshOrientationBinding;
			if (Name == TEXT("scale")) return &Mesh->ScaleBinding;
			if (Name == TEXT("sub_image_index")) return &Mesh->SubImageIndexBinding;
			if (Name == TEXT("dynamic_material")) return &Mesh->DynamicMaterialBinding;
			if (Name == TEXT("dynamic_material_1")) return &Mesh->DynamicMaterial1Binding;
			if (Name == TEXT("dynamic_material_2")) return &Mesh->DynamicMaterial2Binding;
			if (Name == TEXT("dynamic_material_3")) return &Mesh->DynamicMaterial3Binding;
			if (Name == TEXT("material_random")) return &Mesh->MaterialRandomBinding;
			if (Name == TEXT("custom_sorting")) return &Mesh->CustomSortingBinding;
			if (Name == TEXT("normalized_age")) return &Mesh->NormalizedAgeBinding;
			if (Name == TEXT("camera_offset")) return &Mesh->CameraOffsetBinding;
			if (Name == TEXT("renderer_visibility")) return &Mesh->RendererVisibilityTagBinding;
			if (Name == TEXT("mesh_index")) return &Mesh->MeshIndexBinding;
		}
		else if (UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderer))
		{
			if (Name == TEXT("position")) return &Ribbon->PositionBinding;
			if (Name == TEXT("color")) return &Ribbon->ColorBinding;
			if (Name == TEXT("velocity")) return &Ribbon->VelocityBinding;
			if (Name == TEXT("normalized_age")) return &Ribbon->NormalizedAgeBinding;
			if (Name == TEXT("ribbon_twist")) return &Ribbon->RibbonTwistBinding;
			if (Name == TEXT("ribbon_width")) return &Ribbon->RibbonWidthBinding;
			if (Name == TEXT("ribbon_facing")) return &Ribbon->RibbonFacingBinding;
			if (Name == TEXT("ribbon_id")) return &Ribbon->RibbonIdBinding;
			if (Name == TEXT("ribbon_link_order")) return &Ribbon->RibbonLinkOrderBinding;
			if (Name == TEXT("material_random")) return &Ribbon->MaterialRandomBinding;
			if (Name == TEXT("dynamic_material")) return &Ribbon->DynamicMaterialBinding;
			if (Name == TEXT("dynamic_material_1")) return &Ribbon->DynamicMaterial1Binding;
			if (Name == TEXT("dynamic_material_2")) return &Ribbon->DynamicMaterial2Binding;
			if (Name == TEXT("dynamic_material_3")) return &Ribbon->DynamicMaterial3Binding;
			if (Name == TEXT("ribbon_uv_distance")) return &Ribbon->RibbonUVDistance;
			if (Name == TEXT("u0_override")) return &Ribbon->U0OverrideBinding;
			if (Name == TEXT("v0_range_override")) return &Ribbon->V0RangeOverrideBinding;
			if (Name == TEXT("u1_override")) return &Ribbon->U1OverrideBinding;
			if (Name == TEXT("v1_range_override")) return &Ribbon->V1RangeOverrideBinding;
		}
		else if (UNiagaraLightRendererProperties* Light = Cast<UNiagaraLightRendererProperties>(Renderer))
		{
			if (Name == TEXT("light_rendering_enabled")) return &Light->LightRenderingEnabledBinding;
			if (Name == TEXT("light_exponent")) return &Light->LightExponentBinding;
			if (Name == TEXT("position")) return &Light->PositionBinding;
			if (Name == TEXT("color")) return &Light->ColorBinding;
			if (Name == TEXT("radius")) return &Light->RadiusBinding;
			if (Name == TEXT("volumetric_scattering")) return &Light->VolumetricScatteringBinding;
			if (Name == TEXT("renderer_visibility")) return &Light->RendererVisibilityTagBinding;
		}
		else if (UNiagaraComponentRendererProperties* Component = Cast<UNiagaraComponentRendererProperties>(Renderer))
		{
			if (Name == TEXT("enabled")) return &Component->EnabledBinding;
			if (Name == TEXT("renderer_visibility")) return &Component->RendererVisibilityTagBinding;
		}
		return nullptr;
	}

void AppendNamedBindings(UNiagaraRendererProperties* Renderer, TArray<TSharedPtr<FJsonValue>>& OutBindings){
		if (UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
		{
			AddBinding(OutBindings, TEXT("position"), Sprite->PositionBinding);
			AddBinding(OutBindings, TEXT("color"), Sprite->ColorBinding);
			AddBinding(OutBindings, TEXT("velocity"), Sprite->VelocityBinding);
			AddBinding(OutBindings, TEXT("sprite_rotation"), Sprite->SpriteRotationBinding);
			AddBinding(OutBindings, TEXT("sprite_size"), Sprite->SpriteSizeBinding);
			AddBinding(OutBindings, TEXT("sprite_facing"), Sprite->SpriteFacingBinding);
			AddBinding(OutBindings, TEXT("sprite_alignment"), Sprite->SpriteAlignmentBinding);
			AddBinding(OutBindings, TEXT("sub_image_index"), Sprite->SubImageIndexBinding);
			AddBinding(OutBindings, TEXT("dynamic_material"), Sprite->DynamicMaterialBinding);
			AddBinding(OutBindings, TEXT("dynamic_material_1"), Sprite->DynamicMaterial1Binding);
			AddBinding(OutBindings, TEXT("dynamic_material_2"), Sprite->DynamicMaterial2Binding);
			AddBinding(OutBindings, TEXT("dynamic_material_3"), Sprite->DynamicMaterial3Binding);
			AddBinding(OutBindings, TEXT("camera_offset"), Sprite->CameraOffsetBinding);
			AddBinding(OutBindings, TEXT("uv_scale"), Sprite->UVScaleBinding);
			AddBinding(OutBindings, TEXT("pivot_offset"), Sprite->PivotOffsetBinding);
			AddBinding(OutBindings, TEXT("material_random"), Sprite->MaterialRandomBinding);
			AddBinding(OutBindings, TEXT("custom_sorting"), Sprite->CustomSortingBinding);
			AddBinding(OutBindings, TEXT("normalized_age"), Sprite->NormalizedAgeBinding);
			AddBinding(OutBindings, TEXT("renderer_visibility"), Sprite->RendererVisibilityTagBinding);
		}
		else if (UNiagaraMeshRendererProperties* Mesh = Cast<UNiagaraMeshRendererProperties>(Renderer))
		{
			AddBinding(OutBindings, TEXT("position"), Mesh->PositionBinding);
			AddBinding(OutBindings, TEXT("color"), Mesh->ColorBinding);
			AddBinding(OutBindings, TEXT("velocity"), Mesh->VelocityBinding);
			AddBinding(OutBindings, TEXT("mesh_orientation"), Mesh->MeshOrientationBinding);
			AddBinding(OutBindings, TEXT("scale"), Mesh->ScaleBinding);
			AddBinding(OutBindings, TEXT("sub_image_index"), Mesh->SubImageIndexBinding);
			AddBinding(OutBindings, TEXT("dynamic_material"), Mesh->DynamicMaterialBinding);
			AddBinding(OutBindings, TEXT("dynamic_material_1"), Mesh->DynamicMaterial1Binding);
			AddBinding(OutBindings, TEXT("dynamic_material_2"), Mesh->DynamicMaterial2Binding);
			AddBinding(OutBindings, TEXT("dynamic_material_3"), Mesh->DynamicMaterial3Binding);
			AddBinding(OutBindings, TEXT("material_random"), Mesh->MaterialRandomBinding);
			AddBinding(OutBindings, TEXT("custom_sorting"), Mesh->CustomSortingBinding);
			AddBinding(OutBindings, TEXT("normalized_age"), Mesh->NormalizedAgeBinding);
			AddBinding(OutBindings, TEXT("camera_offset"), Mesh->CameraOffsetBinding);
			AddBinding(OutBindings, TEXT("renderer_visibility"), Mesh->RendererVisibilityTagBinding);
			AddBinding(OutBindings, TEXT("mesh_index"), Mesh->MeshIndexBinding);
		}
		else if (UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderer))
		{
			AddBinding(OutBindings, TEXT("position"), Ribbon->PositionBinding);
			AddBinding(OutBindings, TEXT("color"), Ribbon->ColorBinding);
			AddBinding(OutBindings, TEXT("velocity"), Ribbon->VelocityBinding);
			AddBinding(OutBindings, TEXT("normalized_age"), Ribbon->NormalizedAgeBinding);
			AddBinding(OutBindings, TEXT("ribbon_twist"), Ribbon->RibbonTwistBinding);
			AddBinding(OutBindings, TEXT("ribbon_width"), Ribbon->RibbonWidthBinding);
			AddBinding(OutBindings, TEXT("ribbon_facing"), Ribbon->RibbonFacingBinding);
			AddBinding(OutBindings, TEXT("ribbon_id"), Ribbon->RibbonIdBinding);
			AddBinding(OutBindings, TEXT("ribbon_link_order"), Ribbon->RibbonLinkOrderBinding);
			AddBinding(OutBindings, TEXT("material_random"), Ribbon->MaterialRandomBinding);
			AddBinding(OutBindings, TEXT("dynamic_material"), Ribbon->DynamicMaterialBinding);
			AddBinding(OutBindings, TEXT("dynamic_material_1"), Ribbon->DynamicMaterial1Binding);
			AddBinding(OutBindings, TEXT("dynamic_material_2"), Ribbon->DynamicMaterial2Binding);
			AddBinding(OutBindings, TEXT("dynamic_material_3"), Ribbon->DynamicMaterial3Binding);
			AddBinding(OutBindings, TEXT("ribbon_uv_distance"), Ribbon->RibbonUVDistance);
			AddBinding(OutBindings, TEXT("u0_override"), Ribbon->U0OverrideBinding);
			AddBinding(OutBindings, TEXT("v0_range_override"), Ribbon->V0RangeOverrideBinding);
			AddBinding(OutBindings, TEXT("u1_override"), Ribbon->U1OverrideBinding);
			AddBinding(OutBindings, TEXT("v1_range_override"), Ribbon->V1RangeOverrideBinding);
		}
		else if (UNiagaraLightRendererProperties* Light = Cast<UNiagaraLightRendererProperties>(Renderer))
		{
			AddBinding(OutBindings, TEXT("light_rendering_enabled"), Light->LightRenderingEnabledBinding);
			AddBinding(OutBindings, TEXT("light_exponent"), Light->LightExponentBinding);
			AddBinding(OutBindings, TEXT("position"), Light->PositionBinding);
			AddBinding(OutBindings, TEXT("color"), Light->ColorBinding);
			AddBinding(OutBindings, TEXT("radius"), Light->RadiusBinding);
			AddBinding(OutBindings, TEXT("volumetric_scattering"), Light->VolumetricScatteringBinding);
			AddBinding(OutBindings, TEXT("renderer_visibility"), Light->RendererVisibilityTagBinding);
		}
		else if (UNiagaraComponentRendererProperties* Component = Cast<UNiagaraComponentRendererProperties>(Renderer))
		{
			AddBinding(OutBindings, TEXT("enabled"), Component->EnabledBinding);
			AddBinding(OutBindings, TEXT("renderer_visibility"), Component->RendererVisibilityTagBinding);
			for (const FNiagaraComponentPropertyBinding& PropertyBinding : Component->PropertyBindings)
			{
				OutBindings.Add(MakeShared<FJsonValueObject>(BindingJson(
					PropertyBinding.PropertyName.ToString(),
					BindingAttribute(PropertyBinding.AttributeBinding))));
			}
		}
	}

TArray<FNiagaraMaterialAttributeBinding>* MaterialBindings(UNiagaraRendererProperties* Renderer){
		if (UNiagaraSpriteRendererProperties* Sprite = Cast<UNiagaraSpriteRendererProperties>(Renderer))
		{
			return &Sprite->MaterialParameterBindings;
		}
		if (UNiagaraMeshRendererProperties* Mesh = Cast<UNiagaraMeshRendererProperties>(Renderer))
		{
			return &Mesh->MaterialParameterBindings;
		}
		if (UNiagaraRibbonRendererProperties* Ribbon = Cast<UNiagaraRibbonRendererProperties>(Renderer))
		{
			return &Ribbon->MaterialParameterBindings;
		}
		return nullptr;
	}

bool MaterialTypeAllowed(const FNiagaraTypeDefinition& Type){
		switch (ClassifyType(Type).Kind)
		{
		case UserParamKind::Bool:
		case UserParamKind::Int:
		case UserParamKind::Float:
		case UserParamKind::Vec2:
		case UserParamKind::Vec3:
		case UserParamKind::Vec4:
		case UserParamKind::Color:
			return true;
		default:
			return false;
		}
	}

FString MaterialTypeName(const FNiagaraTypeDefinition& Type){
		const UserParamType Classified = ClassifyType(Type);
		return PublicTypeName(Type, Classified);
	}

bool LoadTarget(const TSharedPtr<FJsonObject>& Params, EmitterTarget& OutTarget, FUnrealMCPResult& OutError);

bool LoadRenderer(const TSharedPtr<FJsonObject>& Params, EmitterTarget& OutTarget, int32& OutIndex, UNiagaraRendererProperties*& OutRenderer, FUnrealMCPResult& OutError){
		if (!LoadTarget(Params, OutTarget, OutError))
		{
			return false;
		}
		bool bPresent = false;
		FString Code;
		FString Error;
		if (!ReadIndex(Params, TEXT("index"), true, OutIndex, bPresent, Code, Error))
		{
			OutError = FUnrealMCPResult::Error(Code, Error);
			return false;
		}
		const TArray<UNiagaraRendererProperties*>& Renderers = OutTarget.Emitter->GetRenderers();
		if (!Renderers.IsValidIndex(OutIndex) || !Renderers[OutIndex])
		{
			OutError = IndexNotFoundError(
				TEXT("RendererNotFound"), TEXT("renderer"), TEXT("renderer_count"), OutIndex, Renderers.Num());
			return false;
		}
		OutRenderer = Renderers[OutIndex];
		if (RendererTypeName(OutRenderer) == TEXT("other"))
		{
			OutError = FUnrealMCPResult::Error(TEXT("UnsupportedRenderer"), TEXT("Renderer type 'other' cannot be edited"));
			return false;
		}
		return true;
	}

bool LoadTarget(const TSharedPtr<FJsonObject>& Params, EmitterTarget& OutTarget, FUnrealMCPResult& OutError){
		FString Error;
		const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
		UObject* Asset = nullptr;
		if (Path.IsEmpty() || Path.Contains(TEXT("*")))
		{
			Error = TEXT("Exact asset path is required");
		}
		else
		{
			Asset = FUnrealMCPUtils::LoadAsset(Path, Error);
		}
		if (!Asset)
		{
			OutError = FUnrealMCPResult::Error(TEXT("AssetNotFound"), Error);
			return false;
		}
		OutTarget = ResolveEmitterTarget(Asset, Params);
		if (!OutTarget.Emitter)
		{
			OutError = FUnrealMCPResult::Error(OutTarget.Code, OutTarget.Error, OutTarget.Details);
			return false;
		}
		return true;
	}

FUnrealMCPResult FinishInputEdit(
		const EmitterTarget& Target,
		const TSharedPtr<FJsonObject>& Params,
		UNiagaraScript* Script,
		UNiagaraGraph* Graph,
		int32 ModuleIndex,
		const BoundInput& Bound){
		NotifyGraphNeedsRecompile(Graph);
		TArray<ResolvedInput> Updated;
		CollectInputs(Target.Emitter, Script, *Bound.Node, Updated);
		int32 UpdatedIndex = INDEX_NONE;
		FString Code;
		FString Error;
		TSharedPtr<FJsonObject> InputJsonValue;
		if (FindResolvedInput(Updated, Bound.Input.Name, UpdatedIndex, Code, Error))
		{
			InputJsonValue = InputJson(Target.Emitter, Script, *Bound.Node, Updated[UpdatedIndex], !Bound.Name.Contains(TEXT(".")));
			InputJsonValue->SetStringField(TEXT("name"), Bound.Name);
		}
		else
		{
			InputJsonValue = MakeShared<FJsonObject>();
			InputJsonValue->SetStringField(TEXT("name"), Bound.Name);
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		AddTargetIdentity(Payload, Target);
		AddScriptStage(Payload, Target.Emitter, Script, FUnrealMCPUtils::GetStringParam(Params, TEXT("stage")));
		Payload->SetNumberField(TEXT("index"), ModuleIndex);
		Payload->SetObjectField(TEXT("input"), InputJsonValue);
		return FinishTarget(Target, Params, Payload);
	}

bool CurveChannelAllowed(const UClass* Class, const FString& Name){
		if (Class == UNiagaraDataInterfaceCurve::StaticClass())
		{
			return Name == TEXT("value");
		}
		if (Class == UNiagaraDataInterfaceVector2DCurve::StaticClass())
		{
			return Name == TEXT("x") || Name == TEXT("y");
		}
		if (Class == UNiagaraDataInterfaceVectorCurve::StaticClass())
		{
			return Name == TEXT("x") || Name == TEXT("y") || Name == TEXT("z");
		}
		if (Class == UNiagaraDataInterfaceVector4Curve::StaticClass())
		{
			return Name == TEXT("x") || Name == TEXT("y") || Name == TEXT("z") || Name == TEXT("w");
		}
		if (Class == UNiagaraDataInterfaceColorCurve::StaticClass())
		{
			return Name == TEXT("r") || Name == TEXT("g") || Name == TEXT("b") || Name == TEXT("a");
		}
		return false;
	}

FString DataInterfaceTypeName(const UClass* DataClass){
		if (const DataAssetProperty* Property = FindDataAssetProperty(DataClass, FString()))
		{
			return Property->PublicType;
		}
		return DataClass ? DataClass->GetName() : FString();
	}

TSharedPtr<FJsonObject> DataInterfaceRowJson(const DataInterfaceRow& Row){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Row.Name);
		Json->SetStringField(TEXT("parameter"), Row.Parameter);
		Json->SetStringField(TEXT("type"), DataInterfaceTypeName(Row.DataClass));
		Json->SetStringField(TEXT("di_class"), Row.DataClass ? Row.DataClass->GetName() : FString());
		Json->SetStringField(TEXT("kind"), Row.Kind);
		Json->SetStringField(TEXT("scope"), Row.Scope);
		Json->SetStringField(TEXT("emitter_id"), Row.EmitterId);
		Json->SetStringField(TEXT("emitter_name"), Row.EmitterName);
		Json->SetStringField(TEXT("stage"), Row.Stage);
		if (Row.ModuleIndex != INDEX_NONE)
		{
			Json->SetNumberField(TEXT("module_index"), Row.ModuleIndex);
		}
		Json->SetStringField(TEXT("module_name"), Row.ModuleName);
		Json->SetStringField(TEXT("input"), Row.Input);
		Json->SetStringField(
			TEXT("outer"),
			Row.Data && Row.Data->GetOuter() ? Row.Data->GetOuter()->GetPathName() : FString());
		Json->SetStringField(TEXT("asset"), DataAssetPath(Row.Data));
		Json->SetObjectField(TEXT("assets"), DataAssetMap(Row.Data));
		const DataAssetProperty* Property = FindDataAssetProperty(Row.DataClass, FString());
		Json->SetStringField(
			TEXT("asset_class"),
			Property && Property->AssetClass ? Property->AssetClass->GetName() : FString());
		Json->SetStringField(TEXT("source"), Row.Source);
		Json->SetBoolField(TEXT("supported"), IsAssetDataClass(Row.DataClass));
		return Json;
	}

void AddDataInterfaceRow(
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		const DataInterfaceRow& Row,
		bool bDedupe){
		if (bDedupe && Row.Data)
		{
			if (Seen.Contains(Row.Data))
			{
				return;
			}
			Seen.Add(Row.Data);
		}
		Rows.Add(Row);
	}

DataInterfaceRow MakeDataInterfaceRow(
		UNiagaraDataInterface* Data,
		const FString& FullName,
		const FString& Kind,
		const FString& Scope,
		const FString& EmitterId,
		const FString& EmitterName,
		const FString& Source){
		DataInterfaceRow Row;
		Row.Data = Data;
		Row.DataClass = Data ? Data->GetClass() : nullptr;
		Row.Parameter = FullName;
		Row.Name = ShortUserName(FullName);
		Row.Kind = Kind;
		Row.Scope = Scope;
		Row.EmitterId = EmitterId;
		Row.EmitterName = EmitterName;
		Row.Source = Source;
		return Row;
	}

void CollectStoreDataInterfaces(
		FNiagaraParameterStore& Store,
		const FString& Scope,
		const FString& EmitterId,
		const FString& EmitterName,
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		ScanBudget& Budget){
		TArray<FNiagaraVariable> Variables;
		Store.GetParameters(Variables);
		for (const FNiagaraVariable& Variable : Variables)
		{
			if (!Budget.Consume())
			{
				return;
			}
			if (!Variable.GetType().IsValid() || !Variable.GetType().IsDataInterface())
			{
				continue;
			}
			UNiagaraDataInterface* Data = Store.GetDataInterface(Variable);
			if (!Data)
			{
				continue;
			}
			AddDataInterfaceRow(
				Rows,
				Seen,
				MakeDataInterfaceRow(
					Data,
					Variable.GetName().ToString(),
					TEXT("user_parameter"),
					Scope,
					EmitterId,
					EmitterName,
					TEXT("parameter_store")),
				true);
		}
	}

void CollectEditorParameterDataInterfaces(
		UObject* Adapter,
		const FString& Scope,
		const FString& EmitterId,
		const FString& EmitterName,
		TArray<DataInterfaceRow>& Rows,
		TSet<UNiagaraDataInterface*>& Seen,
		ScanBudget& Budget){
		ForEachEditorParameterDataInterface(
			Adapter,
			[&Rows, &Seen, &Scope, &EmitterId, &EmitterName](const FNiagaraVariable& Variable, UNiagaraDataInterface* Data)
			{
				AddDataInterfaceRow(
					Rows,
					Seen,
					MakeDataInterfaceRow(
						Data,
						Variable.GetName().ToString(),
						TEXT("user_parameter"),
						Scope,
						EmitterId,
						EmitterName,
						TEXT("editor_parameter")),
					true);
			},
			&Budget);
	}
}
