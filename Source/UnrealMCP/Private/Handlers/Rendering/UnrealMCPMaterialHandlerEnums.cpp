// Enum tables and converters split out of UnrealMCPMaterialHandler.cpp.
#include "Handlers/Rendering/UnrealMCPMaterialHandlerShared.h"

namespace _MaterialHandler
{
	const PropertyPin GPropertyPins[] = {
		{TEXT("base_color"), MP_BaseColor},
		{TEXT("metallic"), MP_Metallic},
		{TEXT("specular"), MP_Specular},
		{TEXT("roughness"), MP_Roughness},
		{TEXT("anisotropy"), MP_Anisotropy},
		{TEXT("normal"), MP_Normal},
		{TEXT("tangent"), MP_Tangent},
		{TEXT("emissive"), MP_EmissiveColor},
		{TEXT("opacity"), MP_Opacity},
		{TEXT("opacity_mask"), MP_OpacityMask},
		{TEXT("world_position_offset"), MP_WorldPositionOffset},
		{TEXT("world_displacement"), MP_WorldDisplacement},
		{TEXT("tessellation_multiplier"), MP_TessellationMultiplier},
		{TEXT("subsurface"), MP_SubsurfaceColor},
		{TEXT("clear_coat"), MP_CustomData0},
		{TEXT("clear_coat_roughness"), MP_CustomData1},
		{TEXT("ambient_occlusion"), MP_AmbientOcclusion},
		{TEXT("refraction"), MP_Refraction},
		{TEXT("pixel_depth_offset"), MP_PixelDepthOffset},
		{TEXT("shading_model"), MP_ShadingModel},
		{TEXT("material_attributes"), MP_MaterialAttributes},
	};
	const EnumEntry GDomains[] = {
		{TEXT("surface"), MD_Surface},
		{TEXT("MD_Surface"), MD_Surface},
		{TEXT("deferred_decal"), MD_DeferredDecal},
		{TEXT("MD_DeferredDecal"), MD_DeferredDecal},
		{TEXT("light_function"), MD_LightFunction},
		{TEXT("MD_LightFunction"), MD_LightFunction},
		{TEXT("volume"), MD_Volume},
		{TEXT("MD_Volume"), MD_Volume},
		{TEXT("post_process"), MD_PostProcess},
		{TEXT("MD_PostProcess"), MD_PostProcess},
		{TEXT("ui"), MD_UI},
		{TEXT("MD_UI"), MD_UI},
		{TEXT("runtime_virtual_texture"), MD_RuntimeVirtualTexture},
		{TEXT("MD_RuntimeVirtualTexture"), MD_RuntimeVirtualTexture},
	};
	const EnumEntry GBlendModes[] = {
		{TEXT("opaque"), BLEND_Opaque},
		{TEXT("BLEND_Opaque"), BLEND_Opaque},
		{TEXT("masked"), BLEND_Masked},
		{TEXT("BLEND_Masked"), BLEND_Masked},
		{TEXT("translucent"), BLEND_Translucent},
		{TEXT("BLEND_Translucent"), BLEND_Translucent},
		{TEXT("additive"), BLEND_Additive},
		{TEXT("BLEND_Additive"), BLEND_Additive},
		{TEXT("modulate"), BLEND_Modulate},
		{TEXT("BLEND_Modulate"), BLEND_Modulate},
		{TEXT("alpha_composite"), BLEND_AlphaComposite},
		{TEXT("BLEND_AlphaComposite"), BLEND_AlphaComposite},
		{TEXT("alpha_holdout"), BLEND_AlphaHoldout},
		{TEXT("BLEND_AlphaHoldout"), BLEND_AlphaHoldout},
	};
	const EnumEntry GShadingModels[] = {
		{TEXT("unlit"), MSM_Unlit},
		{TEXT("MSM_Unlit"), MSM_Unlit},
		{TEXT("default_lit"), MSM_DefaultLit},
		{TEXT("MSM_DefaultLit"), MSM_DefaultLit},
		{TEXT("subsurface"), MSM_Subsurface},
		{TEXT("MSM_Subsurface"), MSM_Subsurface},
		{TEXT("preintegrated_skin"), MSM_PreintegratedSkin},
		{TEXT("MSM_PreintegratedSkin"), MSM_PreintegratedSkin},
		{TEXT("clear_coat"), MSM_ClearCoat},
		{TEXT("MSM_ClearCoat"), MSM_ClearCoat},
		{TEXT("subsurface_profile"), MSM_SubsurfaceProfile},
		{TEXT("MSM_SubsurfaceProfile"), MSM_SubsurfaceProfile},
		{TEXT("two_sided_foliage"), MSM_TwoSidedFoliage},
		{TEXT("MSM_TwoSidedFoliage"), MSM_TwoSidedFoliage},
		{TEXT("hair"), MSM_Hair},
		{TEXT("MSM_Hair"), MSM_Hair},
		{TEXT("cloth"), MSM_Cloth},
		{TEXT("MSM_Cloth"), MSM_Cloth},
		{TEXT("eye"), MSM_Eye},
		{TEXT("MSM_Eye"), MSM_Eye},
		{TEXT("single_layer_water"), MSM_SingleLayerWater},
		{TEXT("MSM_SingleLayerWater"), MSM_SingleLayerWater},
		{TEXT("thin_translucent"), MSM_ThinTranslucent},
		{TEXT("MSM_ThinTranslucent"), MSM_ThinTranslucent},
		{TEXT("from_material_expression"), MSM_FromMaterialExpression},
		{TEXT("MSM_FromMaterialExpression"), MSM_FromMaterialExpression},
	};
	const UsageName GUsages[] = {
		{TEXT("skeletal_mesh"), MATUSAGE_SkeletalMesh},
		{TEXT("particle_sprites"), MATUSAGE_ParticleSprites},
		{TEXT("beam_trails"), MATUSAGE_BeamTrails},
		{TEXT("mesh_particles"), MATUSAGE_MeshParticles},
		{TEXT("static_lighting"), MATUSAGE_StaticLighting},
		{TEXT("morph_targets"), MATUSAGE_MorphTargets},
		{TEXT("spline_mesh"), MATUSAGE_SplineMesh},
		{TEXT("instanced_static_meshes"), MATUSAGE_InstancedStaticMeshes},
		{TEXT("geometry_collections"), MATUSAGE_GeometryCollections},
		{TEXT("clothing"), MATUSAGE_Clothing},
		{TEXT("niagara_sprites"), MATUSAGE_NiagaraSprites},
		{TEXT("niagara_ribbons"), MATUSAGE_NiagaraRibbons},
		{TEXT("niagara_mesh_particles"), MATUSAGE_NiagaraMeshParticles},
		{TEXT("geometry_cache"), MATUSAGE_GeometryCache},
		{TEXT("water"), MATUSAGE_Water},
		{TEXT("hair_strands"), MATUSAGE_HairStrands},
		{TEXT("lidar_point_cloud"), MATUSAGE_LidarPointCloud},
		{TEXT("virtual_heightfield_mesh"), MATUSAGE_VirtualHeightfieldMesh},
	};
	const EnumEntry GDecalBlendModes[] = {
		{TEXT("translucent"), DBM_Translucent},
		{TEXT("DBM_Translucent"), DBM_Translucent},
		{TEXT("stain"), DBM_Stain},
		{TEXT("DBM_Stain"), DBM_Stain},
		{TEXT("normal"), DBM_Normal},
		{TEXT("DBM_Normal"), DBM_Normal},
		{TEXT("emissive"), DBM_Emissive},
		{TEXT("DBM_Emissive"), DBM_Emissive},
		{TEXT("dbuffer_color_normal_roughness"), DBM_DBuffer_ColorNormalRoughness},
		{TEXT("DBM_DBuffer_ColorNormalRoughness"), DBM_DBuffer_ColorNormalRoughness},
		{TEXT("dbuffer_color"), DBM_DBuffer_Color},
		{TEXT("DBM_DBuffer_Color"), DBM_DBuffer_Color},
		{TEXT("dbuffer_color_normal"), DBM_DBuffer_ColorNormal},
		{TEXT("DBM_DBuffer_ColorNormal"), DBM_DBuffer_ColorNormal},
		{TEXT("dbuffer_color_roughness"), DBM_DBuffer_ColorRoughness},
		{TEXT("DBM_DBuffer_ColorRoughness"), DBM_DBuffer_ColorRoughness},
		{TEXT("dbuffer_normal"), DBM_DBuffer_Normal},
		{TEXT("DBM_DBuffer_Normal"), DBM_DBuffer_Normal},
		{TEXT("dbuffer_normal_roughness"), DBM_DBuffer_NormalRoughness},
		{TEXT("DBM_DBuffer_NormalRoughness"), DBM_DBuffer_NormalRoughness},
		{TEXT("dbuffer_roughness"), DBM_DBuffer_Roughness},
		{TEXT("DBM_DBuffer_Roughness"), DBM_DBuffer_Roughness},
		{TEXT("dbuffer_emissive"), DBM_DBuffer_Emissive},
		{TEXT("DBM_DBuffer_Emissive"), DBM_DBuffer_Emissive},
		{TEXT("dbuffer_alpha_composite"), DBM_DBuffer_AlphaComposite},
		{TEXT("DBM_DBuffer_AlphaComposite"), DBM_DBuffer_AlphaComposite},
		{TEXT("dbuffer_emissive_alpha_composite"), DBM_DBuffer_EmissiveAlphaComposite},
		{TEXT("DBM_DBuffer_EmissiveAlphaComposite"), DBM_DBuffer_EmissiveAlphaComposite},
		{TEXT("volumetric_distance_function"), DBM_Volumetric_DistanceFunction},
		{TEXT("DBM_Volumetric_DistanceFunction"), DBM_Volumetric_DistanceFunction},
		{TEXT("alpha_composite"), DBM_AlphaComposite},
		{TEXT("DBM_AlphaComposite"), DBM_AlphaComposite},
		{TEXT("ambient_occlusion"), DBM_AmbientOcclusion},
		{TEXT("DBM_AmbientOcclusion"), DBM_AmbientOcclusion},
	};
	const EnumEntry GDecalResponses[] = {
		{TEXT("none"), MDR_None},
		{TEXT("MDR_None"), MDR_None},
		{TEXT("color_normal_roughness"), MDR_ColorNormalRoughness},
		{TEXT("MDR_ColorNormalRoughness"), MDR_ColorNormalRoughness},
		{TEXT("color"), MDR_Color},
		{TEXT("MDR_Color"), MDR_Color},
		{TEXT("color_normal"), MDR_ColorNormal},
		{TEXT("MDR_ColorNormal"), MDR_ColorNormal},
		{TEXT("color_roughness"), MDR_ColorRoughness},
		{TEXT("MDR_ColorRoughness"), MDR_ColorRoughness},
		{TEXT("normal"), MDR_Normal},
		{TEXT("MDR_Normal"), MDR_Normal},
		{TEXT("normal_roughness"), MDR_NormalRoughness},
		{TEXT("MDR_NormalRoughness"), MDR_NormalRoughness},
		{TEXT("roughness"), MDR_Roughness},
		{TEXT("MDR_Roughness"), MDR_Roughness},
	};
	const EnumEntry GTranslucencyLightingModes[] = {
		{TEXT("volumetric_non_directional"), TLM_VolumetricNonDirectional},
		{TEXT("TLM_VolumetricNonDirectional"), TLM_VolumetricNonDirectional},
		{TEXT("volumetric_directional"), TLM_VolumetricDirectional},
		{TEXT("TLM_VolumetricDirectional"), TLM_VolumetricDirectional},
		{TEXT("volumetric_per_vertex_non_directional"), TLM_VolumetricPerVertexNonDirectional},
		{TEXT("TLM_VolumetricPerVertexNonDirectional"), TLM_VolumetricPerVertexNonDirectional},
		{TEXT("volumetric_per_vertex_directional"), TLM_VolumetricPerVertexDirectional},
		{TEXT("TLM_VolumetricPerVertexDirectional"), TLM_VolumetricPerVertexDirectional},
		{TEXT("surface"), TLM_Surface},
		{TEXT("TLM_Surface"), TLM_Surface},
		{TEXT("surface_per_pixel_lighting"), TLM_SurfacePerPixelLighting},
		{TEXT("TLM_SurfacePerPixelLighting"), TLM_SurfacePerPixelLighting},
	};
	const EnumEntry GRefractionModes[] = {
		{TEXT("index_of_refraction"), RM_IndexOfRefraction},
		{TEXT("RM_IndexOfRefraction"), RM_IndexOfRefraction},
		{TEXT("pixel_normal_offset"), RM_PixelNormalOffset},
		{TEXT("RM_PixelNormalOffset"), RM_PixelNormalOffset},
	};
	const EnumEntry GBlendableLocations[] = {
		{TEXT("after_tonemapping"), BL_AfterTonemapping},
		{TEXT("BL_AfterTonemapping"), BL_AfterTonemapping},
		{TEXT("before_tonemapping"), BL_BeforeTonemapping},
		{TEXT("BL_BeforeTonemapping"), BL_BeforeTonemapping},
		{TEXT("before_translucency"), BL_BeforeTranslucency},
		{TEXT("BL_BeforeTranslucency"), BL_BeforeTranslucency},
		{TEXT("replacing_tonemapper"), BL_ReplacingTonemapper},
		{TEXT("BL_ReplacingTonemapper"), BL_ReplacingTonemapper},
		{TEXT("ssr_input"), BL_SSRInput},
		{TEXT("BL_SSRInput"), BL_SSRInput},
	};
	const EnumEntry GStencilCompares[] = {
		{TEXT("less"), MSC_Less},
		{TEXT("MSC_Less"), MSC_Less},
		{TEXT("less_equal"), MSC_LessEqual},
		{TEXT("MSC_LessEqual"), MSC_LessEqual},
		{TEXT("greater"), MSC_Greater},
		{TEXT("MSC_Greater"), MSC_Greater},
		{TEXT("greater_equal"), MSC_GreaterEqual},
		{TEXT("MSC_GreaterEqual"), MSC_GreaterEqual},
		{TEXT("equal"), MSC_Equal},
		{TEXT("MSC_Equal"), MSC_Equal},
		{TEXT("not_equal"), MSC_NotEqual},
		{TEXT("MSC_NotEqual"), MSC_NotEqual},
		{TEXT("never"), MSC_Never},
		{TEXT("MSC_Never"), MSC_Never},
		{TEXT("always"), MSC_Always},
		{TEXT("MSC_Always"), MSC_Always},
	};
	const EnumEntry GShadingRates[] = {
		{TEXT("1x1"), MSR_1x1},
		{TEXT("MSR_1x1"), MSR_1x1},
		{TEXT("2x1"), MSR_2x1},
		{TEXT("MSR_2x1"), MSR_2x1},
		{TEXT("1x2"), MSR_1x2},
		{TEXT("MSR_1x2"), MSR_1x2},
		{TEXT("2x2"), MSR_2x2},
		{TEXT("MSR_2x2"), MSR_2x2},
		{TEXT("4x2"), MSR_4x2},
		{TEXT("MSR_4x2"), MSR_4x2},
		{TEXT("2x4"), MSR_2x4},
		{TEXT("MSR_2x4"), MSR_2x4},
		{TEXT("4x4"), MSR_4x4},
		{TEXT("MSR_4x4"), MSR_4x4},
	};
	const ExtraBoolSpec GExtraBools[] = {
		{TEXT("separate_translucency"), ExtraBool::SeparateTranslucency},
		{TEXT("responsive_aa"), ExtraBool::ResponsiveAA},
		{TEXT("dither_opacity_mask"), ExtraBool::DitherOpacityMask},
		{TEXT("allow_negative_emissive_color"), ExtraBool::AllowNegativeEmissiveColor},
		{TEXT("mobile_separate_translucency"), ExtraBool::MobileSeparateTranslucency},
		{TEXT("write_only_alpha"), ExtraBool::WriteOnlyAlpha},
		{TEXT("generate_spherical_particle_normals"), ExtraBool::GenerateSphericalParticleNormals},
		{TEXT("emissive_dynamic_area_lighting"), ExtraBool::EmissiveDynamicAreaLighting},
		{TEXT("block_gi"), ExtraBool::BlockGI},
		{TEXT("automatically_set_usage"), ExtraBool::AutomaticallySetUsage},
		{TEXT("fully_rough"), ExtraBool::FullyRough},
		{TEXT("use_full_precision"), ExtraBool::UseFullPrecision},
		{TEXT("use_lightmap_directionality"), ExtraBool::UseLightmapDirectionality},
		{TEXT("use_alpha_to_coverage"), ExtraBool::UseAlphaToCoverage},
		{TEXT("preintegrated_gf"), ExtraBool::PreintegratedGF},
		{TEXT("hq_forward_reflections"), ExtraBool::HQForwardReflections},
		{TEXT("blend_sky_light_cubemaps"), ExtraBool::BlendSkyLightCubemaps},
		{TEXT("planar_forward_reflections"), ExtraBool::PlanarForwardReflections},
		{TEXT("normal_curvature_to_roughness"), ExtraBool::NormalCurvatureToRoughness},
		{TEXT("allow_translucent_custom_depth_writes"), ExtraBool::AllowTranslucentCustomDepthWrites},
		{TEXT("wireframe"), ExtraBool::Wireframe},
		{TEXT("write_depth_to_translucent_material"), ExtraBool::WriteDepthToTranslucentMaterial},
		{TEXT("cast_ray_traced_shadows"), ExtraBool::CastRayTracedShadows},
		{TEXT("apply_fogging"), ExtraBool::ApplyFogging},
		{TEXT("apply_cloud_fogging"), ExtraBool::ApplyCloudFogging},
		{TEXT("is_sky"), ExtraBool::IsSky},
		{TEXT("compute_fog_per_pixel"), ExtraBool::ComputeFogPerPixel},
		{TEXT("enable_stencil_test"), ExtraBool::EnableStencilTest},
	};
	const ExtraNumberSpec GExtraNumbers[] = {
		{TEXT("translucency_directional_lighting_intensity"), ExtraNumber::TranslucencyDirectionalLightingIntensity},
		{TEXT("translucent_shadow_density_scale"), ExtraNumber::TranslucentShadowDensityScale},
		{TEXT("translucent_self_shadow_density_scale"), ExtraNumber::TranslucentSelfShadowDensityScale},
		{TEXT("translucent_self_shadow_second_density_scale"), ExtraNumber::TranslucentSelfShadowSecondDensityScale},
		{TEXT("translucent_self_shadow_second_opacity"), ExtraNumber::TranslucentSelfShadowSecondOpacity},
		{TEXT("translucent_backscattering_exponent"), ExtraNumber::TranslucentBackscatteringExponent},
		{TEXT("translucent_shadow_start_offset"), ExtraNumber::TranslucentShadowStartOffset},
	};
	const TCHAR* GInstanceSettingKeys[] = {
		TEXT("path"),
		TEXT("compile"),
		TEXT("save"),
		TEXT("phys_material"),
		TEXT("phys_material_mask"),
		TEXT("physical_material_map"),
		TEXT("blend_mode"),
		TEXT("shading_model"),
		TEXT("two_sided"),
		TEXT("opacity_mask_clip_value"),
		TEXT("dithered_lod_transition"),
		TEXT("cast_dynamic_shadow_as_masked"),
		TEXT("subsurface_profile"),
		TEXT("lightmass"),
		TEXT("clear_overrides"),
	};
	const TCHAR* GClearOverrideNames[] = {
		TEXT("blend_mode"),
		TEXT("shading_model"),
		TEXT("two_sided"),
		TEXT("opacity_mask_clip_value"),
		TEXT("dithered_lod_transition"),
		TEXT("cast_dynamic_shadow_as_masked"),
		TEXT("subsurface_profile"),
		TEXT("lightmass.emissive_boost"),
		TEXT("lightmass.diffuse_boost"),
		TEXT("lightmass.export_resolution_scale"),
		TEXT("lightmass.cast_shadow_as_masked"),
	};
	const PhysMapSlot GPhysMapSlots[] = {
		{TEXT("red"), EPhysicalMaterialMaskColor::Red},
		{TEXT("green"), EPhysicalMaterialMaskColor::Green},
		{TEXT("blue"), EPhysicalMaterialMaskColor::Blue},
		{TEXT("cyan"), EPhysicalMaterialMaskColor::Cyan},
		{TEXT("magenta"), EPhysicalMaterialMaskColor::Magenta},
		{TEXT("yellow"), EPhysicalMaterialMaskColor::Yellow},
		{TEXT("white"), EPhysicalMaterialMaskColor::White},
		{TEXT("black"), EPhysicalMaterialMaskColor::Black},
	};
	bool MatchEnum(const FString& Name, const EnumEntry* Table, int32 Count, int32& OutValue)
	{
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Name.Equals(Table[Index].Name, ESearchCase::IgnoreCase))
			{
				OutValue = Table[Index].Value;
				return true;
			}
		}
		return false;
	}

	const TCHAR* DomainToString(EMaterialDomain Domain)
	{
		switch (Domain)
		{
		case MD_Surface: return TEXT("surface");
		case MD_DeferredDecal: return TEXT("deferred_decal");
		case MD_LightFunction: return TEXT("light_function");
		case MD_Volume: return TEXT("volume");
		case MD_PostProcess: return TEXT("post_process");
		case MD_UI: return TEXT("ui");
		case MD_RuntimeVirtualTexture: return TEXT("runtime_virtual_texture");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* BlendModeToString(EBlendMode BlendMode)
	{
		switch (BlendMode)
		{
		case BLEND_Opaque: return TEXT("opaque");
		case BLEND_Masked: return TEXT("masked");
		case BLEND_Translucent: return TEXT("translucent");
		case BLEND_Additive: return TEXT("additive");
		case BLEND_Modulate: return TEXT("modulate");
		case BLEND_AlphaComposite: return TEXT("alpha_composite");
		case BLEND_AlphaHoldout: return TEXT("alpha_holdout");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* DecalBlendModeToString(EDecalBlendMode BlendMode)
	{
		switch (BlendMode)
		{
		case DBM_Translucent: return TEXT("translucent");
		case DBM_Stain: return TEXT("stain");
		case DBM_Normal: return TEXT("normal");
		case DBM_Emissive: return TEXT("emissive");
		case DBM_DBuffer_ColorNormalRoughness: return TEXT("dbuffer_color_normal_roughness");
		case DBM_DBuffer_Color: return TEXT("dbuffer_color");
		case DBM_DBuffer_ColorNormal: return TEXT("dbuffer_color_normal");
		case DBM_DBuffer_ColorRoughness: return TEXT("dbuffer_color_roughness");
		case DBM_DBuffer_Normal: return TEXT("dbuffer_normal");
		case DBM_DBuffer_NormalRoughness: return TEXT("dbuffer_normal_roughness");
		case DBM_DBuffer_Roughness: return TEXT("dbuffer_roughness");
		case DBM_DBuffer_Emissive: return TEXT("dbuffer_emissive");
		case DBM_DBuffer_AlphaComposite: return TEXT("dbuffer_alpha_composite");
		case DBM_DBuffer_EmissiveAlphaComposite: return TEXT("dbuffer_emissive_alpha_composite");
		case DBM_Volumetric_DistanceFunction: return TEXT("volumetric_distance_function");
		case DBM_AlphaComposite: return TEXT("alpha_composite");
		case DBM_AmbientOcclusion: return TEXT("ambient_occlusion");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* DecalResponseToString(EMaterialDecalResponse Response)
	{
		switch (Response)
		{
		case MDR_None: return TEXT("none");
		case MDR_ColorNormalRoughness: return TEXT("color_normal_roughness");
		case MDR_Color: return TEXT("color");
		case MDR_ColorNormal: return TEXT("color_normal");
		case MDR_ColorRoughness: return TEXT("color_roughness");
		case MDR_Normal: return TEXT("normal");
		case MDR_NormalRoughness: return TEXT("normal_roughness");
		case MDR_Roughness: return TEXT("roughness");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* TranslucencyLightingModeToString(ETranslucencyLightingMode Mode)
	{
		switch (Mode)
		{
		case TLM_VolumetricNonDirectional: return TEXT("volumetric_non_directional");
		case TLM_VolumetricDirectional: return TEXT("volumetric_directional");
		case TLM_VolumetricPerVertexNonDirectional: return TEXT("volumetric_per_vertex_non_directional");
		case TLM_VolumetricPerVertexDirectional: return TEXT("volumetric_per_vertex_directional");
		case TLM_Surface: return TEXT("surface");
		case TLM_SurfacePerPixelLighting: return TEXT("surface_per_pixel_lighting");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* RefractionModeToString(ERefractionMode Mode)
	{
		switch (Mode)
		{
		case RM_IndexOfRefraction: return TEXT("index_of_refraction");
		case RM_PixelNormalOffset: return TEXT("pixel_normal_offset");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* BlendableLocationToString(EBlendableLocation Location)
	{
		switch (Location)
		{
		case BL_AfterTonemapping: return TEXT("after_tonemapping");
		case BL_BeforeTonemapping: return TEXT("before_tonemapping");
		case BL_BeforeTranslucency: return TEXT("before_translucency");
		case BL_ReplacingTonemapper: return TEXT("replacing_tonemapper");
		case BL_SSRInput: return TEXT("ssr_input");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* StencilCompareToString(EMaterialStencilCompare Compare)
	{
		switch (Compare)
		{
		case MSC_Less: return TEXT("less");
		case MSC_LessEqual: return TEXT("less_equal");
		case MSC_Greater: return TEXT("greater");
		case MSC_GreaterEqual: return TEXT("greater_equal");
		case MSC_Equal: return TEXT("equal");
		case MSC_NotEqual: return TEXT("not_equal");
		case MSC_Never: return TEXT("never");
		case MSC_Always: return TEXT("always");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* ShadingRateToString(EMaterialShadingRate Rate)
	{
		switch (Rate)
		{
		case MSR_1x1: return TEXT("1x1");
		case MSR_2x1: return TEXT("2x1");
		case MSR_1x2: return TEXT("1x2");
		case MSR_2x2: return TEXT("2x2");
		case MSR_4x2: return TEXT("4x2");
		case MSR_2x4: return TEXT("2x4");
		case MSR_4x4: return TEXT("4x4");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* ShadingModelToString(EMaterialShadingModel ShadingModel);

	const TCHAR* PrimaryShadingModelName(const UMaterialInterface* Material)
	{
		if (!Material)
		{
			return TEXT("unknown");
		}
		if (Material->IsShadingModelFromMaterialExpression())
		{
			return TEXT("from_material_expression");
		}
		const FMaterialShadingModelField Field = Material->GetShadingModels();
		for (int32 Index = 0; Index < MSM_NUM; ++Index)
		{
			const EMaterialShadingModel Model = static_cast<EMaterialShadingModel>(Index);
			if (Field.HasShadingModel(Model))
			{
				return ShadingModelToString(Model);
			}
		}
		return TEXT("unknown");
	}

	bool ShadingModelSupported(EMaterialShadingModel Model)
	{
		for (const EnumEntry& Entry : GShadingModels)
		{
			if (Entry.Value == Model && FCString::Strncmp(Entry.Name, TEXT("MSM_"), 4) == 0)
			{
				return true;
			}
		}
		return false;
	}

	bool ApplyShadingModel(UMaterial* Material, EMaterialShadingModel Model)
	{
		const TCHAR* EnumName = nullptr;
		for (const EnumEntry& Entry : GShadingModels)
		{
			if (Entry.Value == Model && FCString::Strncmp(Entry.Name, TEXT("MSM_"), 4) == 0)
			{
				EnumName = Entry.Name;
				break;
			}
		}
		FProperty* Property = Material ? Material->GetClass()->FindPropertyByName(TEXT("ShadingModel")) : nullptr;
		if (!Property || !EnumName)
		{
			return false;
		}
		const TCHAR* Result = Property->ImportText(
			EnumName,
			Property->ContainerPtrToValuePtr<void>(Material),
			PPF_None,
			Material);
		if (!Result)
		{
			return false;
		}
		Material->RebuildShadingModelField();
		return true;
	}

	const TCHAR* ShadingModelToString(EMaterialShadingModel ShadingModel)
	{
		switch (ShadingModel)
		{
		case MSM_Unlit: return TEXT("unlit");
		case MSM_DefaultLit: return TEXT("default_lit");
		case MSM_Subsurface: return TEXT("subsurface");
		case MSM_PreintegratedSkin: return TEXT("preintegrated_skin");
		case MSM_ClearCoat: return TEXT("clear_coat");
		case MSM_SubsurfaceProfile: return TEXT("subsurface_profile");
		case MSM_TwoSidedFoliage: return TEXT("two_sided_foliage");
		case MSM_Hair: return TEXT("hair");
		case MSM_Cloth: return TEXT("cloth");
		case MSM_Eye: return TEXT("eye");
		case MSM_SingleLayerWater: return TEXT("single_layer_water");
		case MSM_ThinTranslucent: return TEXT("thin_translucent");
		case MSM_FromMaterialExpression: return TEXT("from_material_expression");
		default: return TEXT("unknown");
		}
	}

	bool UsageSupportsFlags(EMaterialDomain Domain)
	{
		return Domain == MD_Surface || Domain == MD_DeferredDecal || Domain == MD_Volume;
	}

	void SetUsageFlag(UMaterial* Material, EMaterialUsage Usage, bool bValue)
	{
		switch (Usage)
		{
		case MATUSAGE_SkeletalMesh: Material->bUsedWithSkeletalMesh = bValue; break;
		case MATUSAGE_ParticleSprites: Material->bUsedWithParticleSprites = bValue; break;
		case MATUSAGE_BeamTrails: Material->bUsedWithBeamTrails = bValue; break;
		case MATUSAGE_MeshParticles: Material->bUsedWithMeshParticles = bValue; break;
		case MATUSAGE_NiagaraSprites: Material->bUsedWithNiagaraSprites = bValue; break;
		case MATUSAGE_NiagaraRibbons: Material->bUsedWithNiagaraRibbons = bValue; break;
		case MATUSAGE_NiagaraMeshParticles: Material->bUsedWithNiagaraMeshParticles = bValue; break;
		case MATUSAGE_StaticLighting: Material->bUsedWithStaticLighting = bValue; break;
		case MATUSAGE_MorphTargets: Material->bUsedWithMorphTargets = bValue; break;
		case MATUSAGE_SplineMesh: Material->bUsedWithSplineMeshes = bValue; break;
		case MATUSAGE_InstancedStaticMeshes: Material->bUsedWithInstancedStaticMeshes = bValue; break;
		case MATUSAGE_GeometryCollections: Material->bUsedWithGeometryCollections = bValue; break;
		case MATUSAGE_Clothing: Material->bUsedWithClothing = bValue; break;
		case MATUSAGE_GeometryCache: Material->bUsedWithGeometryCache = bValue; break;
		case MATUSAGE_Water: Material->bUsedWithWater = bValue; break;
		case MATUSAGE_HairStrands: Material->bUsedWithHairStrands = bValue; break;
		case MATUSAGE_LidarPointCloud: Material->bUsedWithLidarPointCloud = bValue; break;
		case MATUSAGE_VirtualHeightfieldMesh: Material->bUsedWithVirtualHeightfieldMesh = bValue; break;
		default: break;
		}
	}

	bool FindUsage(const FString& Name, EMaterialUsage& OutUsage)
	{
		for (const UsageName& Usage : GUsages)
		{
			if (Name.Equals(Usage.Name, ESearchCase::IgnoreCase))
			{
				OutUsage = Usage.Usage;
				return true;
			}
		}
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> UsageArray(const UMaterial* Material)
	{
		TArray<TSharedPtr<FJsonValue>> Usages;
		if (!Material)
		{
			return Usages;
		}
		for (const UsageName& Usage : GUsages)
		{
			if (Material->GetUsageByFlag(Usage.Usage))
			{
				Usages.Add(MakeShared<FJsonValueString>(FString(Usage.Name)));
			}
		}
		if (Material->bUsedWithEditorCompositing)
		{
			Usages.Add(MakeShared<FJsonValueString>(TEXT("editor_compositing")));
		}
		return Usages;
	}

}
