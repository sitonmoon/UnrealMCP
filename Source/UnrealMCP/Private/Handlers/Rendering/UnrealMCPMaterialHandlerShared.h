// Shared declarations for the material handler: enum tables, converters and settings types.
#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "PhysicalMaterials/PhysicalMaterialMask.h"

namespace _MaterialHandler
{
	enum class ParameterKind : uint8
	{
		Scalar,
		Vector,
		Texture,
		StaticSwitch,
		StaticComponentMask,
		Font,
		RuntimeVirtualTexture,
	};
	struct PropertyPin
	{
		const TCHAR* Name;
		EMaterialProperty Property;
	};
	struct EnumEntry
	{
		const TCHAR* Name;
		int32 Value;
	};
	struct UsageName
	{
		const TCHAR* Name;
		EMaterialUsage Usage;
	};
	enum class ExtraBool : uint8
	{
		SeparateTranslucency,
		ResponsiveAA,
		DitherOpacityMask,
		AllowNegativeEmissiveColor,
		MobileSeparateTranslucency,
		WriteOnlyAlpha,
		GenerateSphericalParticleNormals,
		EmissiveDynamicAreaLighting,
		BlockGI,
		AutomaticallySetUsage,
		FullyRough,
		UseFullPrecision,
		UseLightmapDirectionality,
		UseAlphaToCoverage,
		PreintegratedGF,
		HQForwardReflections,
		BlendSkyLightCubemaps,
		PlanarForwardReflections,
		NormalCurvatureToRoughness,
		AllowTranslucentCustomDepthWrites,
		Wireframe,
		WriteDepthToTranslucentMaterial,
		CastRayTracedShadows,
		ApplyFogging,
		ApplyCloudFogging,
		IsSky,
		ComputeFogPerPixel,
		EnableStencilTest,
		Count
	};
	struct ExtraBoolSpec
	{
		const TCHAR* Name;
		ExtraBool Key;
	};
	enum class ExtraNumber : uint8
	{
		TranslucencyDirectionalLightingIntensity,
		TranslucentShadowDensityScale,
		TranslucentSelfShadowDensityScale,
		TranslucentSelfShadowSecondDensityScale,
		TranslucentSelfShadowSecondOpacity,
		TranslucentBackscatteringExponent,
		TranslucentShadowStartOffset,
		Count
	};
	struct ExtraNumberSpec
	{
		const TCHAR* Name;
		ExtraNumber Key;
	};
	struct PhysMapSlot
	{
		const TCHAR* Name;
		EPhysicalMaterialMaskColor::Type Color;
	};

	extern const PropertyPin GPropertyPins[21];
	extern const EnumEntry GDomains[14];
	extern const EnumEntry GBlendModes[14];
	extern const EnumEntry GShadingModels[26];
	extern const UsageName GUsages[18];
	extern const EnumEntry GDecalBlendModes[34];
	extern const EnumEntry GDecalResponses[16];
	extern const EnumEntry GTranslucencyLightingModes[12];
	extern const EnumEntry GRefractionModes[4];
	extern const EnumEntry GBlendableLocations[10];
	extern const EnumEntry GStencilCompares[16];
	extern const EnumEntry GShadingRates[14];
	extern const ExtraBoolSpec GExtraBools[28];
	extern const ExtraNumberSpec GExtraNumbers[7];
	extern const TCHAR* GInstanceSettingKeys[15];
	extern const TCHAR* GClearOverrideNames[11];
	extern const PhysMapSlot GPhysMapSlots[8];

	bool MatchEnum(const FString& Name, const EnumEntry* Table, int32 Count, int32& OutValue);
	const TCHAR* DomainToString(EMaterialDomain Domain);
	const TCHAR* BlendModeToString(EBlendMode BlendMode);
	const TCHAR* DecalBlendModeToString(EDecalBlendMode BlendMode);
	const TCHAR* DecalResponseToString(EMaterialDecalResponse Response);
	const TCHAR* TranslucencyLightingModeToString(ETranslucencyLightingMode Mode);
	const TCHAR* RefractionModeToString(ERefractionMode Mode);
	const TCHAR* BlendableLocationToString(EBlendableLocation Location);
	const TCHAR* StencilCompareToString(EMaterialStencilCompare Compare);
	const TCHAR* ShadingRateToString(EMaterialShadingRate Rate);
	const TCHAR* ShadingModelToString(EMaterialShadingModel ShadingModel);
	const TCHAR* PrimaryShadingModelName(const UMaterialInterface* Material);
	bool ShadingModelSupported(EMaterialShadingModel Model);
	bool ApplyShadingModel(UMaterial* Material, EMaterialShadingModel Model);
	bool UsageSupportsFlags(EMaterialDomain Domain);
	void SetUsageFlag(UMaterial* Material, EMaterialUsage Usage, bool bValue);
	bool FindUsage(const FString& Name, EMaterialUsage& OutUsage);
	TArray<TSharedPtr<FJsonValue>> UsageArray(const UMaterial* Material);
}
