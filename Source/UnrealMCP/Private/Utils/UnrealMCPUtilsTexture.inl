// Split from UnrealMCPUtils.cpp. Method definitions only; helpers stay in the main translation unit.

FUnrealMCPTextureSettings FUnrealMCPUtils::ReadTextureSettings(const UTexture* Texture)
{
	FUnrealMCPTextureSettings Settings;
	Settings.bSRGB = Texture->SRGB != 0;
	Settings.Compression = Texture->CompressionSettings.GetValue();
	Settings.Quality = Texture->CompressionQuality.GetValue();
	Settings.bCompressionNoAlpha = Texture->CompressionNoAlpha != 0;
	Settings.MaxTextureSize = Texture->MaxTextureSize;
	Settings.LODGroup = Texture->LODGroup.GetValue();
	Settings.LODBias = Texture->LODBias;
	Settings.MipGen = Texture->MipGenSettings.GetValue();
	Settings.Filter = Texture->Filter.GetValue();
	Settings.bNeverStream = Texture->NeverStream != 0;
	Settings.bFlipGreenChannel = Texture->bFlipGreenChannel != 0;
	Settings.AdjustBrightness = Texture->AdjustBrightness;
	Settings.AdjustBrightnessCurve = Texture->AdjustBrightnessCurve;
	Settings.AdjustVibrance = Texture->AdjustVibrance;
	Settings.AdjustSaturation = Texture->AdjustSaturation;
	Settings.AdjustRGBCurve = Texture->AdjustRGBCurve;
	Settings.AdjustHue = Texture->AdjustHue;
	Settings.AdjustMinAlpha = Texture->AdjustMinAlpha;
	Settings.AdjustMaxAlpha = Texture->AdjustMaxAlpha;
	Settings.bChromaKey = Texture->bChromaKeyTexture;
	Settings.ChromaKeyThreshold = Texture->ChromaKeyThreshold;
	Settings.ChromaKeyColor = Texture->ChromaKeyColor;
	Settings.PowerOfTwo = Texture->PowerOfTwoMode.GetValue();
	Settings.PaddingColor = Texture->PaddingColor;
	Settings.bVirtualTextureStreaming = Texture->VirtualTextureStreaming != 0;
	Settings.CompositeTexture = Texture->CompositeTexture;
	Settings.CompositeMode = Texture->CompositeTextureMode.GetValue();
	Settings.CompositePower = Texture->CompositePower;
	Settings.bDeferCompression = Texture->DeferCompression != 0;
	Settings.LossyCompression = Texture->LossyCompressionAmount.GetValue();
	Settings.bDitherMipMapAlpha = Texture->bDitherMipMapAlpha != 0;
	Settings.AlphaCoverageThresholds = Texture->AlphaCoverageThresholds;
	Settings.bPreserveBorder = Texture->bPreserveBorder != 0;
	Settings.bForcePVRTC4 = Texture->bForcePVRTC4 != 0;
	Settings.bUseLegacyGamma = Texture->bUseLegacyGamma != 0;
	Settings.MipLoad = static_cast<int32>(Texture->MipLoadOptions);
	Settings.Downscale = Texture->Downscale.Default;
	Settings.DownscaleOptions = static_cast<int32>(Texture->DownscaleOptions);
	return Settings;
}

void FUnrealMCPUtils::ApplyTextureSettings(UTexture* Texture, const FUnrealMCPTextureSettings& Settings)
{
	Texture->SRGB = Settings.bSRGB ? 1 : 0;
	Texture->CompressionSettings = static_cast<TextureCompressionSettings>(Settings.Compression);
	Texture->CompressionQuality = static_cast<ETextureCompressionQuality>(Settings.Quality);
	Texture->CompressionNoAlpha = Settings.bCompressionNoAlpha ? 1 : 0;
	Texture->MaxTextureSize = Settings.MaxTextureSize;
	Texture->LODGroup = static_cast<TextureGroup>(Settings.LODGroup);
	Texture->LODBias = Settings.LODBias;
	Texture->MipGenSettings = static_cast<TextureMipGenSettings>(Settings.MipGen);
	Texture->Filter = static_cast<TextureFilter>(Settings.Filter);
	Texture->NeverStream = Settings.bNeverStream ? 1 : 0;
	Texture->bFlipGreenChannel = Settings.bFlipGreenChannel ? 1 : 0;
	Texture->AdjustBrightness = Settings.AdjustBrightness;
	Texture->AdjustBrightnessCurve = Settings.AdjustBrightnessCurve;
	Texture->AdjustVibrance = Settings.AdjustVibrance;
	Texture->AdjustSaturation = Settings.AdjustSaturation;
	Texture->AdjustRGBCurve = Settings.AdjustRGBCurve;
	Texture->AdjustHue = Settings.AdjustHue;
	Texture->AdjustMinAlpha = Settings.AdjustMinAlpha;
	Texture->AdjustMaxAlpha = Settings.AdjustMaxAlpha;
	Texture->bChromaKeyTexture = Settings.bChromaKey;
	Texture->ChromaKeyThreshold = Settings.ChromaKeyThreshold;
	Texture->ChromaKeyColor = Settings.ChromaKeyColor;
	Texture->PowerOfTwoMode = static_cast<ETexturePowerOfTwoSetting::Type>(Settings.PowerOfTwo);
	Texture->PaddingColor = Settings.PaddingColor;
	Texture->VirtualTextureStreaming = Settings.bVirtualTextureStreaming ? 1 : 0;
	Texture->CompositeTexture = Settings.CompositeTexture;
	Texture->CompositeTextureMode = static_cast<ECompositeTextureMode>(Settings.CompositeMode);
	Texture->CompositePower = Settings.CompositePower;
	Texture->DeferCompression = Settings.bDeferCompression ? 1 : 0;
	Texture->LossyCompressionAmount = static_cast<ETextureLossyCompressionAmount>(Settings.LossyCompression);
	Texture->bDitherMipMapAlpha = Settings.bDitherMipMapAlpha ? 1 : 0;
	Texture->AlphaCoverageThresholds = Settings.AlphaCoverageThresholds;
	Texture->bPreserveBorder = Settings.bPreserveBorder ? 1 : 0;
	Texture->bForcePVRTC4 = Settings.bForcePVRTC4 ? 1 : 0;
	Texture->bUseLegacyGamma = Settings.bUseLegacyGamma ? 1 : 0;
	Texture->MipLoadOptions = static_cast<ETextureMipLoadOptions>(Settings.MipLoad);
	Texture->Downscale.Default = Settings.Downscale;
	Texture->DownscaleOptions = static_cast<ETextureDownscaleOptions>(Settings.DownscaleOptions);
}

bool FUnrealMCPUtils::TextureSettingsEqual(const FUnrealMCPTextureSettings& A, const FUnrealMCPTextureSettings& B)
{
	return A.bSRGB == B.bSRGB
		&& A.Compression == B.Compression
		&& A.Quality == B.Quality
		&& A.bCompressionNoAlpha == B.bCompressionNoAlpha
		&& A.MaxTextureSize == B.MaxTextureSize
		&& A.LODGroup == B.LODGroup
		&& A.LODBias == B.LODBias
		&& A.MipGen == B.MipGen
		&& A.Filter == B.Filter
		&& A.bNeverStream == B.bNeverStream
		&& A.bFlipGreenChannel == B.bFlipGreenChannel
		&& _Utils::TextureSettings_NearlyEqual(A.AdjustBrightness, B.AdjustBrightness)
		&& _Utils::TextureSettings_NearlyEqual(A.AdjustBrightnessCurve, B.AdjustBrightnessCurve)
		&& _Utils::TextureSettings_NearlyEqual(A.AdjustVibrance, B.AdjustVibrance)
		&& _Utils::TextureSettings_NearlyEqual(A.AdjustSaturation, B.AdjustSaturation)
		&& _Utils::TextureSettings_NearlyEqual(A.AdjustRGBCurve, B.AdjustRGBCurve)
		&& _Utils::TextureSettings_NearlyEqual(A.AdjustHue, B.AdjustHue)
		&& _Utils::TextureSettings_NearlyEqual(A.AdjustMinAlpha, B.AdjustMinAlpha)
		&& _Utils::TextureSettings_NearlyEqual(A.AdjustMaxAlpha, B.AdjustMaxAlpha)
		&& A.bChromaKey == B.bChromaKey
		&& _Utils::TextureSettings_NearlyEqual(A.ChromaKeyThreshold, B.ChromaKeyThreshold)
		&& A.ChromaKeyColor == B.ChromaKeyColor
		&& A.PowerOfTwo == B.PowerOfTwo
		&& A.PaddingColor == B.PaddingColor
		&& A.bVirtualTextureStreaming == B.bVirtualTextureStreaming
		&& A.CompositeTexture == B.CompositeTexture
		&& A.CompositeMode == B.CompositeMode
		&& _Utils::TextureSettings_NearlyEqual(A.CompositePower, B.CompositePower)
		&& A.bDeferCompression == B.bDeferCompression
		&& A.LossyCompression == B.LossyCompression
		&& A.bDitherMipMapAlpha == B.bDitherMipMapAlpha
		&& _Utils::TextureSettings_NearlyEqual(A.AlphaCoverageThresholds.X, B.AlphaCoverageThresholds.X)
		&& _Utils::TextureSettings_NearlyEqual(A.AlphaCoverageThresholds.Y, B.AlphaCoverageThresholds.Y)
		&& _Utils::TextureSettings_NearlyEqual(A.AlphaCoverageThresholds.Z, B.AlphaCoverageThresholds.Z)
		&& _Utils::TextureSettings_NearlyEqual(A.AlphaCoverageThresholds.W, B.AlphaCoverageThresholds.W)
		&& A.bPreserveBorder == B.bPreserveBorder
		&& A.bForcePVRTC4 == B.bForcePVRTC4
		&& A.bUseLegacyGamma == B.bUseLegacyGamma
		&& A.MipLoad == B.MipLoad
		&& _Utils::TextureSettings_NearlyEqual(A.Downscale, B.Downscale)
		&& A.DownscaleOptions == B.DownscaleOptions;
}

void FUnrealMCPUtils::AppendTextureSettingsJson(const FUnrealMCPTextureSettings& Settings, const TSharedPtr<FJsonObject>& Payload)
{
	Payload->SetBoolField(TEXT("srgb"), Settings.bSRGB);
	Payload->SetStringField(TEXT("compression"), _Utils::TextureSettings_EnumValueToString(_Utils::GCompression, Settings.Compression));
	Payload->SetStringField(TEXT("compression_quality"), _Utils::TextureSettings_EnumValueToString(_Utils::GCompressionQuality, Settings.Quality));
	Payload->SetBoolField(TEXT("compression_no_alpha"), Settings.bCompressionNoAlpha);
	Payload->SetNumberField(TEXT("max_texture_size"), Settings.MaxTextureSize);
	Payload->SetStringField(TEXT("lod_group"), _Utils::TextureSettings_EnumValueToString(_Utils::GLODGroup, Settings.LODGroup));
	Payload->SetNumberField(TEXT("lod_bias"), Settings.LODBias);
	Payload->SetStringField(TEXT("mip_gen"), _Utils::TextureSettings_EnumValueToString(_Utils::GMipGen, Settings.MipGen));
	Payload->SetStringField(TEXT("filter"), _Utils::TextureSettings_EnumValueToString(_Utils::GFilter, Settings.Filter));
	Payload->SetBoolField(TEXT("never_stream"), Settings.bNeverStream);
	Payload->SetBoolField(TEXT("flip_green_channel"), Settings.bFlipGreenChannel);
	Payload->SetNumberField(TEXT("adjust_brightness"), Settings.AdjustBrightness);
	Payload->SetNumberField(TEXT("adjust_brightness_curve"), Settings.AdjustBrightnessCurve);
	Payload->SetNumberField(TEXT("adjust_vibrance"), Settings.AdjustVibrance);
	Payload->SetNumberField(TEXT("adjust_saturation"), Settings.AdjustSaturation);
	Payload->SetNumberField(TEXT("adjust_rgb_curve"), Settings.AdjustRGBCurve);
	Payload->SetNumberField(TEXT("adjust_hue"), Settings.AdjustHue);
	Payload->SetNumberField(TEXT("adjust_min_alpha"), Settings.AdjustMinAlpha);
	Payload->SetNumberField(TEXT("adjust_max_alpha"), Settings.AdjustMaxAlpha);
	Payload->SetBoolField(TEXT("chroma_key"), Settings.bChromaKey);
	Payload->SetNumberField(TEXT("chroma_key_threshold"), Settings.ChromaKeyThreshold);
	Payload->SetObjectField(TEXT("chroma_key_color"), ByteColorToJson(Settings.ChromaKeyColor));
	Payload->SetStringField(TEXT("power_of_two"), _Utils::TextureSettings_EnumValueToString(_Utils::GPowerOfTwo, Settings.PowerOfTwo));
	Payload->SetObjectField(TEXT("padding_color"), ByteColorToJson(Settings.PaddingColor));
	Payload->SetBoolField(TEXT("virtual_texture_streaming"), Settings.bVirtualTextureStreaming);
	Payload->SetStringField(TEXT("composite_texture"), AssetPathOrEmpty(Settings.CompositeTexture));
	Payload->SetStringField(TEXT("composite_texture_mode"), _Utils::TextureSettings_EnumValueToString(_Utils::GCompositeMode, Settings.CompositeMode));
	Payload->SetNumberField(TEXT("composite_power"), Settings.CompositePower);
	Payload->SetBoolField(TEXT("defer_compression"), Settings.bDeferCompression);
	Payload->SetStringField(TEXT("lossy_compression"), _Utils::TextureSettings_EnumValueToString(_Utils::GLossyCompression, Settings.LossyCompression));
	Payload->SetBoolField(TEXT("dither_mip_alpha"), Settings.bDitherMipMapAlpha);
	Payload->SetObjectField(TEXT("alpha_coverage_thresholds"), _Utils::TextureSettings_CoverageToJson(Settings.AlphaCoverageThresholds));
	Payload->SetBoolField(TEXT("preserve_border"), Settings.bPreserveBorder);
	Payload->SetBoolField(TEXT("force_pvrtc4"), Settings.bForcePVRTC4);
	Payload->SetBoolField(TEXT("use_legacy_gamma"), Settings.bUseLegacyGamma);
	Payload->SetStringField(TEXT("mip_load"), _Utils::TextureSettings_EnumValueToString(_Utils::GMipLoad, Settings.MipLoad));
	Payload->SetNumberField(TEXT("downscale"), Settings.Downscale);
	Payload->SetStringField(TEXT("downscale_options"), _Utils::TextureSettings_EnumValueToString(_Utils::GDownscaleOptions, Settings.DownscaleOptions));
}

bool FUnrealMCPUtils::BuildTextureSettings(
	const UTexture* Texture,
	const TSharedPtr<FJsonObject>& Params,
	FUnrealMCPTextureSettings& OutDesired,
	bool& bAny,
	FString& OutCode,
	FString& OutError)
{
	bool bSRGB = false;
	bool bCompression = false;
	bool bQuality = false;
	bool bCompressionNoAlpha = false;
	bool bMaxTextureSize = false;
	bool bLODGroup = false;
	bool bLODBias = false;
	bool bMipGen = false;
	bool bFilter = false;
	bool bNeverStream = false;
	bool bFlipGreenChannel = false;
	bool bAdjustBrightness = false;
	bool bAdjustBrightnessCurve = false;
	bool bAdjustVibrance = false;
	bool bAdjustSaturation = false;
	bool bAdjustRGBCurve = false;
	bool bAdjustHue = false;
	bool bAdjustMinAlpha = false;
	bool bAdjustMaxAlpha = false;
	bool bChromaKey = false;
	bool bChromaKeyThreshold = false;
	bool bChromaKeyColor = false;
	bool bPowerOfTwo = false;
	bool bPaddingColor = false;
	bool bVirtualTexture = false;
	bool bCompositeTexture = false;
	bool bCompositeMode = false;
	bool bCompositePower = false;
	bool bDeferCompression = false;
	bool bLossy = false;
	bool bDither = false;
	bool bCoverage = false;
	bool bPreserveBorder = false;
	bool bForcePVRTC4 = false;
	bool bLegacyGamma = false;
	bool bMipLoad = false;
	bool bDownscale = false;
	bool bDownscaleOptions = false;
	bool SRGB = false;
	int32 Compression = 0;
	int32 Quality = 0;
	bool bNoAlpha = false;
	int32 MaxTextureSize = 0;
	int32 LODGroup = 0;
	int32 LODBias = 0;
	int32 MipGen = 0;
	int32 Filter = 0;
	bool bNever = false;
	bool bFlipGreen = false;
	float AdjustBrightness = 0.0f;
	float AdjustBrightnessCurve = 0.0f;
	float AdjustVibrance = 0.0f;
	float AdjustSaturation = 0.0f;
	float AdjustRGBCurve = 0.0f;
	float AdjustHue = 0.0f;
	float AdjustMinAlpha = 0.0f;
	float AdjustMaxAlpha = 0.0f;
	bool bChroma = false;
	float ChromaKeyThreshold = 0.0f;
	FColor ChromaKeyColor = FColor::Black;
	int32 PowerOfTwo = 0;
	FColor PaddingColor = FColor::Black;
	bool bVirtual = false;
	UTexture* CompositeTexture = nullptr;
	int32 CompositeMode = 0;
	float CompositePower = 0.0f;
	bool bDefer = false;
	int32 Lossy = 0;
	bool bDitherMip = false;
	FVector4 Coverage = FVector4(0.0f, 0.0f, 0.0f, 0.0f);
	bool bPreserve = false;
	bool bPvrtc = false;
	bool bLegacy = false;
	int32 MipLoad = 0;
	float Downscale = 0.0f;
	int32 DownscaleOptions = 0;

	bAny = false;
	if (!TryReadPresentBool(Params, TEXT("srgb"), bSRGB, SRGB, OutError)
		|| !_Utils::TextureSettings_ReadEnumField(Params, TEXT("compression"), _Utils::GCompression, TEXT("TC_"), bCompression, Compression, OutError)
		|| !_Utils::TextureSettings_ReadEnumField(Params, TEXT("compression_quality"), _Utils::GCompressionQuality, TEXT("TCQ_"), bQuality, Quality, OutError)
		|| !TryReadPresentBool(Params, TEXT("compression_no_alpha"), bCompressionNoAlpha, bNoAlpha, OutError)
		|| !TryReadPresentInt(Params, TEXT("max_texture_size"), bMaxTextureSize, MaxTextureSize, OutError)
		|| !TryReadPresentInt(Params, TEXT("lod_bias"), bLODBias, LODBias, OutError)
		|| !_Utils::TextureSettings_ReadEnumField(Params, TEXT("mip_gen"), _Utils::GMipGen, TEXT("TMGS_"), bMipGen, MipGen, OutError)
		|| !_Utils::TextureSettings_ReadEnumField(Params, TEXT("filter"), _Utils::GFilter, TEXT("TF_"), bFilter, Filter, OutError)
		|| !TryReadPresentBool(Params, TEXT("never_stream"), bNeverStream, bNever, OutError)
		|| !TryReadPresentBool(Params, TEXT("flip_green_channel"), bFlipGreenChannel, bFlipGreen, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("adjust_brightness"), false, 0.0, false, 0.0, bAdjustBrightness, AdjustBrightness, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("adjust_brightness_curve"), false, 0.0, false, 0.0, bAdjustBrightnessCurve, AdjustBrightnessCurve, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("adjust_vibrance"), true, 0.0, true, 1.0, bAdjustVibrance, AdjustVibrance, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("adjust_saturation"), false, 0.0, false, 0.0, bAdjustSaturation, AdjustSaturation, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("adjust_rgb_curve"), false, 0.0, false, 0.0, bAdjustRGBCurve, AdjustRGBCurve, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("adjust_hue"), true, 0.0, true, 360.0, bAdjustHue, AdjustHue, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("adjust_min_alpha"), false, 0.0, false, 0.0, bAdjustMinAlpha, AdjustMinAlpha, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("adjust_max_alpha"), false, 0.0, false, 0.0, bAdjustMaxAlpha, AdjustMaxAlpha, OutError)
		|| !TryReadPresentBool(Params, TEXT("chroma_key"), bChromaKey, bChroma, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("chroma_key_threshold"), true, 0.0, false, 0.0, bChromaKeyThreshold, ChromaKeyThreshold, OutError)
		|| !_Utils::TextureSettings_ReadPresentColor(Params, TEXT("chroma_key_color"), Texture->ChromaKeyColor, bChromaKeyColor, ChromaKeyColor, OutError)
		|| !_Utils::TextureSettings_ReadEnumField(Params, TEXT("power_of_two"), _Utils::GPowerOfTwo, TEXT("ETexturePowerOfTwoSetting::"), bPowerOfTwo, PowerOfTwo, OutError)
		|| !_Utils::TextureSettings_ReadPresentColor(Params, TEXT("padding_color"), Texture->PaddingColor, bPaddingColor, PaddingColor, OutError)
		|| !TryReadPresentBool(Params, TEXT("virtual_texture_streaming"), bVirtualTexture, bVirtual, OutError)
		|| !_Utils::TextureSettings_ReadEnumField(Params, TEXT("composite_texture_mode"), _Utils::GCompositeMode, TEXT("CTM_"), bCompositeMode, CompositeMode, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("composite_power"), false, 0.0, false, 0.0, bCompositePower, CompositePower, OutError)
		|| !TryReadPresentBool(Params, TEXT("defer_compression"), bDeferCompression, bDefer, OutError)
		|| !_Utils::TextureSettings_ReadEnumField(Params, TEXT("lossy_compression"), _Utils::GLossyCompression, TEXT("TLCA_"), bLossy, Lossy, OutError)
		|| !TryReadPresentBool(Params, TEXT("dither_mip_alpha"), bDither, bDitherMip, OutError)
		|| !_Utils::TextureSettings_ReadPresentCoverage(Params, Texture->AlphaCoverageThresholds, bCoverage, Coverage, OutError)
		|| !TryReadPresentBool(Params, TEXT("preserve_border"), bPreserveBorder, bPreserve, OutError)
		|| !TryReadPresentBool(Params, TEXT("force_pvrtc4"), bForcePVRTC4, bPvrtc, OutError)
		|| !TryReadPresentBool(Params, TEXT("use_legacy_gamma"), bLegacyGamma, bLegacy, OutError)
		|| !_Utils::TextureSettings_ReadEnumField(Params, TEXT("mip_load"), _Utils::GMipLoad, TEXT("ETextureMipLoadOptions::"), bMipLoad, MipLoad, OutError)
		|| !_Utils::TextureSettings_ReadRangedFloat(Params, TEXT("downscale"), true, 0.0, true, 8.0, bDownscale, Downscale, OutError)
		|| !_Utils::TextureSettings_ReadEnumField(Params, TEXT("downscale_options"), _Utils::GDownscaleOptions, TEXT("ETextureDownscaleOptions::"), bDownscaleOptions, DownscaleOptions, OutError))
	{
		OutCode = TEXT("InvalidRequest");
		return false;
	}
	if (Params.IsValid() && Params->HasField(TEXT("lod_group")))
	{
		FString GroupText;
		if (!Params->TryGetStringField(TEXT("lod_group"), GroupText) || GroupText.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("lod_group must be a string");
			return false;
		}
		bool bGroupMatched = false;
		for (const _Utils::TextureSettings_EnumEntry& Entry : _Utils::GLODGroup)
		{
			if (_Utils::TextureSettings_GroupNameMatches(GroupText, Entry.Name))
			{
				LODGroup = Entry.Value;
				bGroupMatched = true;
				break;
			}
		}
		if (!bGroupMatched)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Unknown lod_group '%s'"), *GroupText);
			return false;
		}
		bLODGroup = true;
	}
	if (bMaxTextureSize && MaxTextureSize < 0)
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("max_texture_size must be >= 0");
		return false;
	}
	if (!_Utils::TextureSettings_ReadCompositeTexture(Texture, Params, bCompositeTexture, CompositeTexture, OutCode, OutError))
	{
		return false;
	}

	bAny = bSRGB || bCompression || bQuality || bCompressionNoAlpha || bMaxTextureSize || bLODGroup
		|| bLODBias || bMipGen || bFilter || bNeverStream || bFlipGreenChannel
		|| bAdjustBrightness || bAdjustBrightnessCurve || bAdjustVibrance || bAdjustSaturation || bAdjustRGBCurve
		|| bAdjustHue || bAdjustMinAlpha || bAdjustMaxAlpha || bChromaKey || bChromaKeyThreshold || bChromaKeyColor
		|| bPowerOfTwo || bPaddingColor || bVirtualTexture || bCompositeTexture || bCompositeMode || bCompositePower
		|| bDeferCompression || bLossy || bDither || bCoverage || bPreserveBorder || bForcePVRTC4 || bLegacyGamma
		|| bMipLoad || bDownscale || bDownscaleOptions;

	FUnrealMCPTextureSettings Desired = ReadTextureSettings(Texture);
	if (bSRGB) Desired.bSRGB = SRGB;
	if (bCompression) Desired.Compression = Compression;
	if (bQuality) Desired.Quality = Quality;
	if (bCompressionNoAlpha) Desired.bCompressionNoAlpha = bNoAlpha;
	if (bMaxTextureSize) Desired.MaxTextureSize = NormalizeMaxTextureSize(Texture, MaxTextureSize);
	if (bLODGroup) Desired.LODGroup = LODGroup;
	if (bLODBias) Desired.LODBias = LODBias;
	if (bMipGen) Desired.MipGen = MipGen;
	if (bFilter) Desired.Filter = Filter;
	if (bNeverStream) Desired.bNeverStream = bNever;
	if (bFlipGreenChannel) Desired.bFlipGreenChannel = bFlipGreen;
	if (bAdjustBrightness) Desired.AdjustBrightness = AdjustBrightness;
	if (bAdjustBrightnessCurve) Desired.AdjustBrightnessCurve = AdjustBrightnessCurve;
	if (bAdjustVibrance) Desired.AdjustVibrance = AdjustVibrance;
	if (bAdjustSaturation) Desired.AdjustSaturation = AdjustSaturation;
	if (bAdjustRGBCurve) Desired.AdjustRGBCurve = AdjustRGBCurve;
	if (bAdjustHue) Desired.AdjustHue = AdjustHue;
	if (bAdjustMinAlpha) Desired.AdjustMinAlpha = AdjustMinAlpha;
	if (bAdjustMaxAlpha) Desired.AdjustMaxAlpha = AdjustMaxAlpha;
	if (bChromaKey) Desired.bChromaKey = bChroma;
	if (bChromaKeyThreshold) Desired.ChromaKeyThreshold = ChromaKeyThreshold;
	if (bChromaKeyColor) Desired.ChromaKeyColor = ChromaKeyColor;
	if (bPowerOfTwo) Desired.PowerOfTwo = PowerOfTwo;
	if (bPaddingColor) Desired.PaddingColor = PaddingColor;
	if (bVirtualTexture) Desired.bVirtualTextureStreaming = bVirtual;
	if (bCompositeTexture) Desired.CompositeTexture = CompositeTexture;
	if (bCompositeMode) Desired.CompositeMode = CompositeMode;
	if (bCompositePower) Desired.CompositePower = CompositePower;
	if (bDeferCompression) Desired.bDeferCompression = bDefer;
	if (bLossy) Desired.LossyCompression = Lossy;
	if (bDither) Desired.bDitherMipMapAlpha = bDitherMip;
	if (bCoverage) Desired.AlphaCoverageThresholds = Coverage;
	if (bPreserveBorder) Desired.bPreserveBorder = bPreserve;
	if (bForcePVRTC4) Desired.bForcePVRTC4 = bPvrtc;
	if (bLegacyGamma) Desired.bUseLegacyGamma = bLegacy;
	if (bMipLoad) Desired.MipLoad = MipLoad;
	if (bDownscale) Desired.Downscale = Downscale;
	if (bDownscaleOptions) Desired.DownscaleOptions = DownscaleOptions;
	if ((bCompression || bSRGB) && _Utils::TextureSettings_PreventsSRGB(Desired.Compression))
	{
		Desired.bSRGB = false;
	}
	OutDesired = Desired;
	return true;
}

bool FUnrealMCPUtils::ReadTextureAddress(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, int32& OutValue, FString& OutError)
{
	return _Utils::TextureSettings_ReadEnumField(Params, Key, _Utils::GAddress, TEXT("TA_"), bPresent, OutValue, OutError);
}

FString FUnrealMCPUtils::TextureAddressToString(int32 Value)
{
	return _Utils::TextureSettings_EnumValueToString(_Utils::GAddress, Value);
}

bool FUnrealMCPUtils::ReadTextureFilter(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, int32& OutValue, FString& OutError)
{
	return _Utils::TextureSettings_ReadEnumField(Params, Key, _Utils::GFilter, TEXT("TF_"), bPresent, OutValue, OutError);
}

FString FUnrealMCPUtils::TextureFilterToString(int32 Value)
{
	return _Utils::TextureSettings_EnumValueToString(_Utils::GFilter, Value);
}

FUnrealMCPTextureSource FUnrealMCPUtils::ReadTextureSource(const UTexture* Texture)
{
	FUnrealMCPTextureSource Source;
	if (Texture && Texture->Source.IsValid())
	{
		Source.bValid = true;
		Source.SizeX = Texture->Source.GetSizeX();
		Source.SizeY = Texture->Source.GetSizeY();
		Source.SliceCount = Texture->Source.GetNumSlices();
		Source.SourceMipCount = Texture->Source.GetNumMips();
		Source.BlockCount = Texture->Source.GetNumBlocks();
		Source.LayerCount = Texture->Source.GetNumLayers();
		Source.SourceFormat = _Utils::TextureSettings_EnumValueToString(_Utils::GSourceFormat, Texture->Source.GetFormat());
	}
	return Source;
}

void FUnrealMCPUtils::AppendTextureSourceJson(const FUnrealMCPTextureSource& Source, const TSharedPtr<FJsonObject>& Payload, bool bIncludeSliceCount)
{
	Payload->SetNumberField(TEXT("size_x"), Source.SizeX);
	Payload->SetNumberField(TEXT("size_y"), Source.SizeY);
	if (bIncludeSliceCount)
	{
		Payload->SetNumberField(TEXT("slice_count"), Source.SliceCount);
	}
	Payload->SetStringField(TEXT("source_format"), Source.SourceFormat);
	Payload->SetNumberField(TEXT("source_mip_count"), Source.SourceMipCount);
	Payload->SetNumberField(TEXT("block_count"), Source.BlockCount);
	Payload->SetNumberField(TEXT("layer_count"), Source.LayerCount);
}

TArray<FString> FUnrealMCPUtils::TextureSourceFiles(const UTexture* Texture)
{
	TArray<FString> Filenames;
	if (Texture && Texture->AssetImportData)
	{
		Texture->AssetImportData->ExtractFilenames(Filenames);
	}
	return Filenames;
}

TArray<TSharedPtr<FJsonValue>> FUnrealMCPUtils::StringArrayToJson(const TArray<FString>& Values)
{
	TArray<TSharedPtr<FJsonValue>> Json;
	Json.Reserve(Values.Num());
	for (const FString& Value : Values)
	{
		Json.Add(MakeShared<FJsonValueString>(Value));
	}
	return Json;
}

FString FUnrealMCPUtils::PixelFormatToString(int32 FormatValue)
{
	const EPixelFormat Format = static_cast<EPixelFormat>(FormatValue);
	if (Format == PF_Unknown)
	{
		return FString();
	}
#define UNREALMCP_PIXEL_FORMAT(Name) \
	if (Format == Name) \
	{ \
		FString Text(TEXT(#Name)); \
		Text.RemoveFromStart(TEXT("PF_")); \
		return Text.ToLower(); \
	}
	FOREACH_ENUM_EPIXELFORMAT(UNREALMCP_PIXEL_FORMAT)
#undef UNREALMCP_PIXEL_FORMAT
	if (Format == PF_ETC2_R11_EAC)
	{
		return TEXT("etc2_r11_eac");
	}
	if (Format == PF_ETC2_RG11_EAC)
	{
		return TEXT("etc2_rg11_eac");
	}
	return FString();
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::ByteColorToJson(const FColor& Color)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	Json->SetNumberField(TEXT("r"), Color.R);
	Json->SetNumberField(TEXT("g"), Color.G);
	Json->SetNumberField(TEXT("b"), Color.B);
	Json->SetNumberField(TEXT("a"), Color.A);
	return Json;
}

int32 FUnrealMCPUtils::NormalizeMaxTextureSize(const UTexture* Texture, int32 Size)
{
	if (Size <= 0)
	{
		return 0;
	}
	const int32 Maximum = static_cast<int32>(Texture->GetMaximumDimension());
	return FMath::Min<int32>(FMath::RoundUpToPowerOfTwo(Size), Maximum);
}

FString FUnrealMCPUtils::ResolveExistingFile(const FString& File, FString& OutError)
{
	if (File.IsEmpty())
	{
		OutError = TEXT("file is required");
		return FString();
	}
	FString Full = File;
	FPaths::NormalizeFilename(Full);
	if (FPaths::IsRelative(Full))
	{
		Full = FPaths::ConvertRelativePathToFull(Full);
	}
	if (!FPaths::FileExists(Full))
	{
		OutError = FString::Printf(TEXT("File does not exist: %s"), *File);
		return FString();
	}
	return Full;
}

bool FUnrealMCPUtils::MatchesExtension(const FString& Extension, const TCHAR* const* Extensions, int32 Count)
{
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (Extension.Equals(Extensions[Index], ESearchCase::IgnoreCase))
		{
			return true;
		}
	}
	return false;
}

bool FUnrealMCPUtils::ReadTextureColorSpace(const TSharedPtr<FJsonObject>& Params, int32& OutMode, FString& OutError)
{
	bool bPresent = false;
	OutMode = static_cast<int32>(ETextureSourceColorSpace::Auto);
	return _Utils::TextureSettings_ReadEnumField(Params, TEXT("color_space"), _Utils::GColorSpace, TEXT("ETextureSourceColorSpace::"), bPresent, OutMode, OutError);
}

UObject* FUnrealMCPUtils::ImportTextureObject(
	UPackage* Package,
	const FString& AssetName,
	const FString& FullFile,
	UClass* Class,
	int32 ColorSpaceMode,
	bool& bCanceled,
	FString& OutError)
{
	bCanceled = false;
	TArray<uint8> Probe;
	if (!FFileHelper::LoadFileToArray(Probe, *FullFile))
	{
		OutError = FString::Printf(TEXT("Failed to read file '%s'"), *FullFile);
		return nullptr;
	}
	Probe.Empty();

	_Utils::TextureSettings_FactoryScope FactoryScope(static_cast<ETextureSourceColorSpace>(ColorSpaceMode));
	if (!FactoryScope.Factory)
	{
		OutError = TEXT("Failed to create texture factory");
		return nullptr;
	}

	UTextureFactory::SuppressImportOverwriteDialog();
	return FactoryScope.Factory->ImportObject(
		Class,
		Package,
		*AssetName,
		RF_Public | RF_Standalone,
		FullFile,
		nullptr,
		bCanceled);
}

bool FUnrealMCPUtils::ReimportTexture(
	UTexture* Texture,
	const TSharedPtr<FJsonObject>& Params,
	TFunctionRef<bool(const FString& Extension)> IsSupported,
	FString& OutCode,
	FString& OutError)
{
	const bool bHasFile = Params.IsValid() && Params->HasField(TEXT("file"));
	const TArray<FString> Sources = TextureSourceFiles(Texture);
	FString Preferred;
	if (bHasFile)
	{
		FString FileText;
		if (!Params->TryGetStringField(TEXT("file"), FileText))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("file must be a string");
			return false;
		}
		if (Sources.Num() > 1)
		{
			OutCode = TEXT("MultipleSourceFiles");
			OutError = TEXT("file cannot be changed when the texture has multiple source files");
			return false;
		}
		if (FileText.IsEmpty())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("file must be a non-empty string");
			return false;
		}
		Preferred = ResolveExistingFile(FileText, OutError);
		if (Preferred.IsEmpty())
		{
			OutCode = TEXT("SourceFileMissing");
			return false;
		}
		const FString Extension = FPaths::GetExtension(Preferred);
		if (!IsSupported(Extension))
		{
			OutCode = TEXT("UnsupportedFile");
			OutError = FString::Printf(TEXT("Unsupported texture file extension '%s'"), *Extension);
			return false;
		}
	}
	else if (Sources.Num() == 0 || Sources[0].IsEmpty() || !FPaths::FileExists(Sources[0]))
	{
		const FString Recorded = Sources.Num() > 0 ? Sources[0] : FString();
		OutCode = TEXT("SourceFileMissing");
		OutError = Recorded.IsEmpty()
			? TEXT("Texture has no source file")
			: FString::Printf(TEXT("Source file does not exist: %s"), *Recorded);
		return false;
	}

	if (!CheckoutForEdit(Texture, OutError))
	{
		OutCode = TEXT("CheckoutFailed");
		return false;
	}
	if (!Texture->AssetImportData)
	{
		Texture->AssetImportData = NewObject<UAssetImportData>(Texture, TEXT("AssetImportData"));
	}

	const bool bImported = FReimportManager::Instance()->Reimport(
		Texture,
		false,
		false,
		Preferred,
		nullptr,
		INDEX_NONE,
		false,
		true);
	if (!bImported)
	{
		OutCode = TEXT("ImportFailed");
		OutError = TEXT("Texture reimport failed");
		return false;
	}
	return true;
}
