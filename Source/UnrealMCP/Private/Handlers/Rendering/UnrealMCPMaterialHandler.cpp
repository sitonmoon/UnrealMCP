#include "Handlers/Rendering/UnrealMCPMaterialHandler.h"
#include "Handlers/Rendering/UnrealMCPMaterialHandlerShared.h"

#include "Factories/MaterialFactoryNew.h"
#include "Factories/MaterialFunctionFactoryNew.h"
#include "Factories/MaterialInstanceConstantFactoryNew.h"
#include "MaterialEditingLibrary.h"
#include "MaterialGraph/MaterialGraph.h"
#include "MaterialGraph/MaterialGraphNode.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionComment.h"
#include "Materials/MaterialExpressionMaterialFunctionCall.h"
#include "Materials/MaterialExpressionFunctionInput.h"
#include "Materials/MaterialExpressionFunctionOutput.h"
#include "Materials/MaterialExpressionTextureBase.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialParameterCollection.h"
#include "Engine/Font.h"
#include "Engine/SubsurfaceProfile.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "PhysicalMaterials/PhysicalMaterialMask.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "VT/RuntimeVirtualTexture.h"

namespace _MaterialHandler
{
	bool ParsePropertyPin(const FString& Name, EMaterialProperty& OutProperty, FString& OutError)
	{
		if (Name.Equals(TEXT("diffuse_color"), ESearchCase::IgnoreCase) || Name.Equals(TEXT("specular_color"), ESearchCase::IgnoreCase))
		{
			OutError = FString::Printf(TEXT("Material property '%s' is not editable"), *Name);
			return false;
		}
		if (Name.Equals(TEXT("custom_data0"), ESearchCase::IgnoreCase))
		{
			OutProperty = MP_CustomData0;
			return true;
		}
		if (Name.Equals(TEXT("custom_data1"), ESearchCase::IgnoreCase))
		{
			OutProperty = MP_CustomData1;
			return true;
		}
		if (Name.StartsWith(TEXT("customized_uv"), ESearchCase::IgnoreCase))
		{
			const FString IndexText = Name.Mid(FCString::Strlen(TEXT("customized_uv")));
			if (IndexText.IsNumeric())
			{
				const int32 Index = FCString::Atoi(*IndexText);
				if (Index >= 0 && Index <= 7)
				{
					OutProperty = static_cast<EMaterialProperty>(MP_CustomizedUVs0 + Index);
					return true;
				}
			}
		}
		for (const PropertyPin& Pin : GPropertyPins)
		{
			if (Name.Equals(Pin.Name, ESearchCase::IgnoreCase))
			{
				OutProperty = Pin.Property;
				return true;
			}
		}
		OutError = FString::Printf(TEXT("Unknown material property '%s'"), *Name);
		return false;
	}

	FString PropertyPinName(EMaterialProperty Property)
	{
		if (Property >= MP_CustomizedUVs0 && Property <= MP_CustomizedUVs7)
		{
			return FString::Printf(TEXT("customized_uv%d"), static_cast<int32>(Property - MP_CustomizedUVs0));
		}
		for (const PropertyPin& Pin : GPropertyPins)
		{
			if (Pin.Property == Property)
			{
				return Pin.Name;
			}
		}
		return FString();
	}

	FString ExpressionId(const UMaterialExpression* Expression)
	{
		if (!Expression)
		{
			return FString();
		}
		if (Expression->MaterialExpressionGuid.IsValid())
		{
			return Expression->MaterialExpressionGuid.ToString(EGuidFormats::DigitsWithHyphens);
		}
		return Expression->GetName();
	}

	FString ExpressionClassLabel(const UClass* Class)
	{
		if (!Class)
		{
			return FString();
		}
		FString Name = Class->GetName();
		Name.RemoveFromStart(TEXT("MaterialExpression"));
		return Name;
	}

	FName InputPinName(UMaterialExpression* Expression, int32 InputIndex)
	{
		if (UMaterialExpressionMaterialFunctionCall* FunctionCall = Cast<UMaterialExpressionMaterialFunctionCall>(Expression))
		{
			return FunctionCall->GetInputNameWithType(InputIndex, false);
		}
		return UMaterialGraphNode::GetShortenPinName(Expression->GetInputName(InputIndex));
	}

	FString OutputPinName(const FExpressionOutput& Output)
	{
		if (!Output.OutputName.IsNone())
		{
			return Output.OutputName.ToString();
		}
		if (Output.MaskR && !Output.MaskG && !Output.MaskB && !Output.MaskA)
		{
			return TEXT("R");
		}
		if (!Output.MaskR && Output.MaskG && !Output.MaskB && !Output.MaskA)
		{
			return TEXT("G");
		}
		if (!Output.MaskR && !Output.MaskG && Output.MaskB && !Output.MaskA)
		{
			return TEXT("B");
		}
		if (!Output.MaskR && !Output.MaskG && !Output.MaskB && Output.MaskA)
		{
			return TEXT("A");
		}
		return FString();
	}

	TSharedPtr<FJsonObject> ExpressionToJson(UMaterialExpression* Expression, bool bIncludeProperties)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("id"), ExpressionId(Expression));
		Json->SetStringField(TEXT("name"), Expression->GetName());
		Json->SetStringField(TEXT("class"), ExpressionClassLabel(Expression->GetClass()));
		Json->SetStringField(TEXT("class_path"), Expression->GetClass()->GetPathName());
		Json->SetNumberField(TEXT("x"), Expression->MaterialExpressionEditorX);
		Json->SetNumberField(TEXT("y"), Expression->MaterialExpressionEditorY);
		Json->SetStringField(TEXT("desc"), Expression->Desc);
		if (Expression->HasAParameterName())
		{
			Json->SetStringField(TEXT("parameter_name"), Expression->GetParameterName().ToString());
		}

		TArray<TSharedPtr<FJsonValue>> Inputs;
		const TArray<FExpressionInput*> ExpressionInputs = Expression->GetInputs();
		for (int32 Index = 0; Index < ExpressionInputs.Num(); ++Index)
		{
			FExpressionInput* Input = ExpressionInputs[Index];
			TSharedPtr<FJsonObject> InputJson = MakeShared<FJsonObject>();
			InputJson->SetStringField(TEXT("name"), InputPinName(Expression, Index).ToString());
			const bool bConnected = Input && Input->Expression;
			InputJson->SetStringField(TEXT("expression_id"), bConnected ? ExpressionId(Input->Expression) : FString());
			InputJson->SetNumberField(TEXT("output_index"), bConnected ? Input->OutputIndex : -1);
			Inputs.Add(MakeShared<FJsonValueObject>(InputJson));
		}
		Json->SetArrayField(TEXT("inputs"), Inputs);

		TArray<TSharedPtr<FJsonValue>> Outputs;
		const TArray<FExpressionOutput>& ExpressionOutputs = Expression->GetOutputs();
		for (int32 Index = 0; Index < ExpressionOutputs.Num(); ++Index)
		{
			TSharedPtr<FJsonObject> OutputJson = MakeShared<FJsonObject>();
			OutputJson->SetStringField(TEXT("name"), OutputPinName(ExpressionOutputs[Index]));
			OutputJson->SetNumberField(TEXT("index"), Index);
			Outputs.Add(MakeShared<FJsonValueObject>(OutputJson));
		}
		Json->SetArrayField(TEXT("outputs"), Outputs);

		if (bIncludeProperties)
		{
			TSharedPtr<FJsonObject> Properties = MakeShared<FJsonObject>();
			for (TFieldIterator<FProperty> It(Expression->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				FProperty* Property = *It;
				if (Property->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient | CPF_Deprecated) || Property->ArrayDim != 1)
				{
					continue;
				}
				const FName PropertyName = Property->GetFName();
				if (PropertyName == TEXT("Material") || PropertyName == TEXT("Function") || PropertyName == TEXT("GraphNode")
					|| PropertyName == TEXT("Outputs") || PropertyName == TEXT("MaterialExpressionGuid")
					|| PropertyName == TEXT("MaterialExpressionEditorX") || PropertyName == TEXT("MaterialExpressionEditorY")
					|| PropertyName == TEXT("Desc"))
				{
					continue;
				}
				void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Expression);
				bool bIsInput = false;
				for (FExpressionInput* Input : ExpressionInputs)
				{
					if (static_cast<void*>(Input) == ValuePtr)
					{
						bIsInput = true;
						break;
					}
				}
				if (bIsInput)
				{
					continue;
				}
				Properties->SetField(
					Property->GetName(),
					FUnrealMCPUtils::JsonValueFromExportText(Property, FUnrealMCPUtils::ExportPropertyValue(Property, Expression)));
			}
			Json->SetObjectField(TEXT("properties"), Properties);
		}
		return Json;
	}

	const TArray<UMaterialExpression*>* ExpressionList(UMaterial* Material, UMaterialFunction* Function)
	{
		if (Material)
		{
			return &Material->Expressions;
		}
		if (Function)
		{
			return &Function->FunctionExpressions;
		}
		return nullptr;
	}

	UMaterialExpression* FindExpression(
		const TArray<UMaterialExpression*>& Expressions,
		const FString& Id,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails = nullptr)
	{
		if (Id.IsEmpty())
		{
			OutError = TEXT("expression is required");
			return nullptr;
		}

		FGuid Guid;
		const bool bGuid = FGuid::Parse(Id, Guid);
		UMaterialExpression* ByName = nullptr;
		for (UMaterialExpression* Expression : Expressions)
		{
			if (!Expression)
			{
				continue;
			}
			if (bGuid && Expression->MaterialExpressionGuid == Guid)
			{
				return Expression;
			}
			if (!bGuid && Expression->GetName().Equals(Id, ESearchCase::IgnoreCase))
			{
				if (ByName && ByName != Expression)
				{
					OutError = FString::Printf(TEXT("Expression '%s' is ambiguous"), *Id);
					return nullptr;
				}
				ByName = Expression;
			}
		}
		if (ByName)
		{
			return ByName;
		}
		TArray<FString> Candidates;
		Candidates.Reserve(Expressions.Num());
		for (const UMaterialExpression* Expression : Expressions)
		{
			if (Expression)
			{
				Candidates.Add(Expression->GetName());
			}
		}
		OutError = FString::Printf(TEXT("Expression '%s' was not found"), *Id)
			+ FUnrealMCPUtils::SuggestNames(Candidates, Id);
		if (OutDetails)
		{
			*OutDetails = FUnrealMCPUtils::NotFoundDetails(
				TEXT("expression"),
				Id,
				FUnrealMCPUtils::SuggestNameMatches(Candidates, Id, 5));
		}
		return nullptr;
	}

	bool IsBlockedExpressionProperty(UMaterialExpression* Expression, FProperty* Property)
	{
		const FName PropertyName = Property->GetFName();
		if (PropertyName == TEXT("Material") || PropertyName == TEXT("Function") || PropertyName == TEXT("GraphNode")
			|| PropertyName == TEXT("Outputs") || PropertyName == TEXT("MaterialExpressionGuid")
			|| PropertyName == TEXT("MaterialExpressionEditorX") || PropertyName == TEXT("MaterialExpressionEditorY")
			|| PropertyName == TEXT("Desc"))
		{
			return true;
		}
		void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Expression);
		for (FExpressionInput* Input : Expression->GetInputs())
		{
			if (static_cast<void*>(Input) == ValuePtr)
			{
				return true;
			}
		}
		return false;
	}

	UClass* ResolveExpressionClass(const FString& InName, FString& OutError)
	{
		const FString Name = InName.TrimStartAndEnd();
		if (Name.IsEmpty())
		{
			OutError = TEXT("class is required");
			return nullptr;
		}

		UClass* Class = nullptr;
		if (Name.StartsWith(TEXT("/")))
		{
			Class = LoadObject<UClass>(nullptr, *Name);
		}
		else
		{
			Class = FindObject<UClass>(ANY_PACKAGE, *Name);
			if (!Class && !Name.StartsWith(TEXT("MaterialExpression")))
			{
				Class = FindObject<UClass>(ANY_PACKAGE, *(TEXT("MaterialExpression") + Name));
			}
			if (!Class)
			{
				const FString ScriptName = Name.StartsWith(TEXT("MaterialExpression")) ? Name : TEXT("MaterialExpression") + Name;
				Class = LoadObject<UClass>(nullptr, *FString::Printf(TEXT("/Script/Engine.%s"), *ScriptName));
			}
		}

		if (!Class || !Class->IsChildOf(UMaterialExpression::StaticClass()))
		{
			OutError = FString::Printf(TEXT("Material expression class not found: %s"), *InName);
			return nullptr;
		}
		if (Class->HasAnyClassFlags(CLASS_Abstract))
		{
			OutError = FString::Printf(TEXT("Material expression class is abstract: %s"), *Class->GetName());
			return nullptr;
		}
		if (Class->IsChildOf(UMaterialExpressionComment::StaticClass()))
		{
			OutError = TEXT("Comment boxes are not edited");
			return nullptr;
		}
		return Class;
	}

	void RefreshOpenGraph(UMaterial* Material, UMaterialFunction* Function)
	{
		if (Material && Material->MaterialGraph && Material->MaterialGraph->Material == Material)
		{
			Material->MaterialGraph->RebuildGraph();
		}
		if (Function && Function->PreviewMaterial && Function->PreviewMaterial->MaterialGraph
			&& Function->PreviewMaterial->MaterialGraph->MaterialFunction == Function)
		{
			Function->PreviewMaterial->MaterialGraph->RebuildGraph();
		}
	}

	void CompileAsset(UObject* Asset, bool bCompile)
	{
		if (!bCompile || !Asset)
		{
			return;
		}
		if (UMaterial* Material = Cast<UMaterial>(Asset))
		{
			UMaterialEditingLibrary::RecompileMaterial(Material);
		}
		else if (UMaterialFunction* Function = Cast<UMaterialFunction>(Asset))
		{
			UMaterialEditingLibrary::UpdateMaterialFunction(Function, nullptr);
		}
		else if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Asset))
		{
			UMaterialEditingLibrary::UpdateMaterialInstance(Instance);
		}
	}

	void AppendCompileErrors(const TSharedPtr<FJsonObject>& Payload, UObject* Asset, bool bCompiled)
	{
		if (!bCompiled || !Payload.IsValid())
		{
			return;
		}
		UMaterialInterface* Interface = Cast<UMaterialInterface>(Asset);
		if (!Interface)
		{
			if (UMaterialFunction* Function = Cast<UMaterialFunction>(Asset))
			{
				Interface = Function->GetPreviewMaterial();
			}
		}
		TArray<TSharedPtr<FJsonValue>> Errors;
		TSet<FString> Seen;
		if (Interface)
		{
			const ERHIFeatureLevel::Type FeatureLevels[] = {
				ERHIFeatureLevel::SM5,
				ERHIFeatureLevel::ES3_1};
			const EMaterialQualityLevel::Type Qualities[] = {
				EMaterialQualityLevel::Low,
				EMaterialQualityLevel::Medium,
				EMaterialQualityLevel::High,
				EMaterialQualityLevel::Epic};
			for (ERHIFeatureLevel::Type FeatureLevel : FeatureLevels)
			{
				for (EMaterialQualityLevel::Type Quality : Qualities)
				{
					const FMaterialResource* Resource = Interface->GetMaterialResource(FeatureLevel, Quality);
					if (!Resource)
					{
						continue;
					}
					for (const FString& CompileError : Resource->GetCompileErrors())
					{
						if (Seen.Contains(CompileError))
						{
							continue;
						}
						Seen.Add(CompileError);
						Errors.Add(MakeShared<FJsonValueString>(CompileError));
					}
				}
			}
		}
		Payload->SetArrayField(TEXT("compile_errors"), Errors);
	}

	FUnrealMCPResult FinishNew(UObject* Asset, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload)
	{
		const bool bCompile = FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true);
		CompileAsset(Asset, bCompile);
		AppendCompileErrors(Payload, Asset, bCompile);
		return FUnrealMCPUtils::FinishAssetWrite(Asset, Params, Payload, true);
	}

	FUnrealMCPResult FinishExisting(UObject* Asset, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonObject>& Payload)
	{
		const bool bCompile = FUnrealMCPUtils::GetBoolParam(Params, TEXT("compile"), true);
		CompileAsset(Asset, bCompile);
		AppendCompileErrors(Payload, Asset, bCompile);
		return FUnrealMCPUtils::FinishAssetWrite(Asset, Params, Payload);
	}

	int32 CountGlobalParameters(UMaterialInterface* Material)
	{
		if (!Material)
		{
			return 0;
		}
		int32 Count = 0;
		auto CountKind = [&Count, Material](auto GetInfo)
		{
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Ids;
			GetInfo(Material, Infos, Ids);
			for (const FMaterialParameterInfo& Info : Infos)
			{
				if (Info.Association == GlobalParameter)
				{
					++Count;
				}
			}
		};
		CountKind([](UMaterialInterface* InMaterial, TArray<FMaterialParameterInfo>& Infos, TArray<FGuid>& Ids)
		{
			InMaterial->GetAllScalarParameterInfo(Infos, Ids);
		});
		CountKind([](UMaterialInterface* InMaterial, TArray<FMaterialParameterInfo>& Infos, TArray<FGuid>& Ids)
		{
			InMaterial->GetAllVectorParameterInfo(Infos, Ids);
		});
		CountKind([](UMaterialInterface* InMaterial, TArray<FMaterialParameterInfo>& Infos, TArray<FGuid>& Ids)
		{
			InMaterial->GetAllTextureParameterInfo(Infos, Ids);
		});
		CountKind([](UMaterialInterface* InMaterial, TArray<FMaterialParameterInfo>& Infos, TArray<FGuid>& Ids)
		{
			InMaterial->GetAllStaticSwitchParameterInfo(Infos, Ids);
		});
		CountKind([](UMaterialInterface* InMaterial, TArray<FMaterialParameterInfo>& Infos, TArray<FGuid>& Ids)
		{
			InMaterial->GetAllStaticComponentMaskParameterInfo(Infos, Ids);
		});
		CountKind([](UMaterialInterface* InMaterial, TArray<FMaterialParameterInfo>& Infos, TArray<FGuid>& Ids)
		{
			InMaterial->GetAllFontParameterInfo(Infos, Ids);
		});
		CountKind([](UMaterialInterface* InMaterial, TArray<FMaterialParameterInfo>& Infos, TArray<FGuid>& Ids)
		{
			InMaterial->GetAllRuntimeVirtualTextureParameterInfo(Infos, Ids);
		});
		return Count;
	}

	void AppendPhysicalMaterial(
		const TSharedPtr<FJsonObject>& Payload,
		const UPhysicalMaterial* PhysMaterial,
		const UPhysicalMaterialMask* PhysMaterialMask,
		const UPhysicalMaterial* const* Map)
	{
		Payload->SetStringField(TEXT("phys_material"), PhysMaterial ? PhysMaterial->GetPathName() : FString());
		Payload->SetStringField(TEXT("phys_material_mask"), PhysMaterialMask ? PhysMaterialMask->GetPathName() : FString());
		TSharedPtr<FJsonObject> MapJson = MakeShared<FJsonObject>();
		for (const PhysMapSlot& Slot : GPhysMapSlots)
		{
			const UPhysicalMaterial* Value = Map ? Map[Slot.Color] : nullptr;
			MapJson->SetStringField(Slot.Name, Value ? Value->GetPathName() : FString());
		}
		Payload->SetObjectField(TEXT("physical_material_map"), MapJson);
	}

	bool GetExtraBool(const UMaterial* Material, ExtraBool Key);
	float GetExtraNumber(const UMaterial* Material, ExtraNumber Key);

	void AppendMaterialDetails(const TSharedPtr<FJsonObject>& Payload, const UMaterial* Material)
	{
		AppendPhysicalMaterial(Payload, Material->PhysMaterial, Material->PhysMaterialMask, Material->PhysicalMaterialMap);
		Payload->SetStringField(TEXT("decal_blend_mode"), DecalBlendModeToString(Material->DecalBlendMode));
		Payload->SetStringField(TEXT("decal_response"), DecalResponseToString(Material->MaterialDecalResponse));
		Payload->SetStringField(TEXT("translucency_lighting_mode"), TranslucencyLightingModeToString(Material->TranslucencyLightingMode));
		Payload->SetBoolField(TEXT("screen_space_reflections"), Material->bScreenSpaceReflections != 0);
		Payload->SetBoolField(TEXT("contact_shadows"), Material->bContactShadows != 0);
		Payload->SetBoolField(TEXT("disable_depth_test"), Material->bDisableDepthTest != 0);
		Payload->SetBoolField(TEXT("output_translucent_velocity"), Material->bOutputTranslucentVelocity != 0);
		Payload->SetBoolField(TEXT("cast_dynamic_shadow_as_masked"), Material->bCastDynamicShadowAsMasked != 0);
		Payload->SetBoolField(TEXT("dithered_lod_transition"), Material->DitheredLODTransition != 0);
		Payload->SetBoolField(TEXT("tangent_space_normal"), Material->bTangentSpaceNormal != 0);
		Payload->SetBoolField(TEXT("use_material_attributes"), Material->bUseMaterialAttributes != 0);
		Payload->SetNumberField(TEXT("num_customized_uvs"), Material->NumCustomizedUVs);
		Payload->SetStringField(TEXT("refraction_mode"), RefractionModeToString(Material->RefractionMode));
		Payload->SetNumberField(TEXT("refraction_depth_bias"), Material->RefractionDepthBias);
		Payload->SetStringField(TEXT("blendable_location"), BlendableLocationToString(Material->BlendableLocation));
		Payload->SetNumberField(TEXT("blendable_priority"), Material->BlendablePriority);
		Payload->SetBoolField(TEXT("is_blendable"), Material->bIsBlendable != 0);
		Payload->SetBoolField(TEXT("blendable_output_alpha"), Material->BlendableOutputAlpha != 0);
		for (const ExtraBoolSpec& Spec : GExtraBools)
		{
			Payload->SetBoolField(Spec.Name, GetExtraBool(Material, Spec.Key));
		}
		for (const ExtraNumberSpec& Spec : GExtraNumbers)
		{
			Payload->SetNumberField(Spec.Name, GetExtraNumber(Material, Spec.Key));
		}
		Payload->SetStringField(TEXT("stencil_compare"), StencilCompareToString(Material->StencilCompare));
		Payload->SetNumberField(TEXT("stencil_ref"), Material->StencilRefValue);
		Payload->SetStringField(TEXT("shading_rate"), ShadingRateToString(Material->ShadingRate));
		Payload->SetObjectField(TEXT("translucent_multiple_scattering_extinction"), FUnrealMCPUtils::ColorToJson(Material->TranslucentMultipleScatteringExtinction));
	}

	void AppendLightmass(const TSharedPtr<FJsonObject>& Payload, const UMaterialInterface* Material, bool bInstance)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetNumberField(TEXT("emissive_boost"), Material->GetEmissiveBoost());
		Json->SetNumberField(TEXT("diffuse_boost"), Material->GetDiffuseBoost());
		Json->SetNumberField(TEXT("export_resolution_scale"), Material->GetExportResolutionScale());
		Json->SetBoolField(TEXT("cast_shadow_as_masked"), Material->GetCastShadowAsMasked());
		if (bInstance)
		{
			Json->SetBoolField(TEXT("override_emissive_boost"), Material->GetOverrideEmissiveBoost());
			Json->SetBoolField(TEXT("override_diffuse_boost"), Material->GetOverrideDiffuseBoost());
			Json->SetBoolField(TEXT("override_export_resolution_scale"), Material->GetOverrideExportResolutionScale());
			Json->SetBoolField(TEXT("override_cast_shadow_as_masked"), Material->GetOverrideCastShadowAsMasked());
		}
		Payload->SetObjectField(TEXT("lightmass"), Json);
	}

	void AppendSubsurface(const TSharedPtr<FJsonObject>& Payload, const UMaterialInterface* Material, const UMaterialInstance* Instance)
	{
		const USubsurfaceProfile* Profile = Material ? Material->GetSubsurfaceProfile_Internal() : nullptr;
		Payload->SetStringField(TEXT("subsurface_profile"), Profile ? Profile->GetPathName() : FString());
		if (Instance)
		{
			Payload->SetBoolField(TEXT("override_subsurface_profile"), Instance->bOverrideSubsurfaceProfile != 0);
		}
	}

	void SetOverrideField(const TSharedPtr<FJsonObject>& Json, const TCHAR* Key, bool bOverride, const TSharedPtr<FJsonValue>& Value)
	{
		Json->SetField(Key, bOverride ? Value : MakeShared<FJsonValueNull>());
	}

	TSharedPtr<FJsonObject> BaseOverridesJson(const UMaterialInstance* Instance)
	{
		const FMaterialInstanceBasePropertyOverrides& Overrides = Instance->BasePropertyOverrides;
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		SetOverrideField(
			Json,
			TEXT("blend_mode"),
			Overrides.bOverride_BlendMode != 0,
			MakeShared<FJsonValueString>(BlendModeToString(Overrides.BlendMode)));
		SetOverrideField(
			Json,
			TEXT("shading_model"),
			Overrides.bOverride_ShadingModel != 0,
			MakeShared<FJsonValueString>(ShadingModelToString(Overrides.ShadingModel)));
		SetOverrideField(
			Json,
			TEXT("two_sided"),
			Overrides.bOverride_TwoSided != 0,
			MakeShared<FJsonValueBoolean>(Overrides.TwoSided != 0));
		SetOverrideField(
			Json,
			TEXT("opacity_mask_clip_value"),
			Overrides.bOverride_OpacityMaskClipValue != 0,
			MakeShared<FJsonValueNumber>(Overrides.OpacityMaskClipValue));
		SetOverrideField(
			Json,
			TEXT("dithered_lod_transition"),
			Overrides.bOverride_DitheredLODTransition != 0,
			MakeShared<FJsonValueBoolean>(Overrides.DitheredLODTransition != 0));
		SetOverrideField(
			Json,
			TEXT("cast_dynamic_shadow_as_masked"),
			Overrides.bOverride_CastDynamicShadowAsMasked != 0,
			MakeShared<FJsonValueBoolean>(Overrides.bCastDynamicShadowAsMasked != 0));
		return Json;
	}

	bool LoadOptionalAsset(
		const FString& Path,
		UClass* ExpectedClass,
		const TCHAR* ErrorCode,
		const TCHAR* TypeLabel,
		UObject*& OutObject,
		FString& OutCode,
		FString& OutError)
	{
		if (Path.IsEmpty())
		{
			OutObject = nullptr;
			return true;
		}
		UObject* Asset = FUnrealMCPUtils::LoadAsset(Path, OutError);
		if (!Asset)
		{
			OutCode = TEXT("AssetNotFound");
			return false;
		}
		if (!Asset->IsA(ExpectedClass))
		{
			OutCode = ErrorCode;
			OutError = FString::Printf(TEXT("Asset '%s' is not a %s"), *Asset->GetPathName(), TypeLabel);
			return false;
		}
		OutObject = Asset;
		return true;
	}

	struct PhysEdit
	{
		bool bMaterial = false;
		bool bMask = false;
		bool bMap = false;
		UPhysicalMaterial* Material = nullptr;
		UPhysicalMaterialMask* Mask = nullptr;
		bool bSlot[EPhysicalMaterialMaskColor::MAX] = {};
		UPhysicalMaterial* Slots[EPhysicalMaterialMaskColor::MAX] = {};

		bool HasAny() const
		{
			return bMaterial || bMask || bMap;
		}
	};

	bool ReadPhysEdit(const TSharedPtr<FJsonObject>& Params, PhysEdit& Out, FString& OutCode, FString& OutError)
	{
		FString Path;
		if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("phys_material"), Out.bMaterial, Path, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		if (Out.bMaterial)
		{
			UObject* Asset = nullptr;
			if (!LoadOptionalAsset(Path, UPhysicalMaterial::StaticClass(), TEXT("NotPhysicalMaterial"), TEXT("Physical Material"), Asset, OutCode, OutError))
			{
				return false;
			}
			Out.Material = Cast<UPhysicalMaterial>(Asset);
		}
		if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("phys_material_mask"), Out.bMask, Path, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		if (Out.bMask)
		{
			UObject* Asset = nullptr;
			if (!LoadOptionalAsset(Path, UPhysicalMaterialMask::StaticClass(), TEXT("NotPhysicalMaterialMask"), TEXT("Physical Material Mask"), Asset, OutCode, OutError))
			{
				return false;
			}
			Out.Mask = Cast<UPhysicalMaterialMask>(Asset);
		}
		if (!Params->HasField(TEXT("physical_material_map")))
		{
			return true;
		}
		const TSharedPtr<FJsonObject> MapObject = FUnrealMCPUtils::GetObjectParam(Params, TEXT("physical_material_map"));
		if (!MapObject.IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("physical_material_map must be an object");
			return false;
		}
		if (MapObject->Values.Num() == 0)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("physical_material_map requires at least one color");
			return false;
		}
		for (const auto& Pair : MapObject->Values)
		{
			const PhysMapSlot* Slot = nullptr;
			for (const PhysMapSlot& Candidate : GPhysMapSlots)
			{
				if (Pair.Key.Equals(Candidate.Name, ESearchCase::IgnoreCase))
				{
					Slot = &Candidate;
					break;
				}
			}
			if (!Slot)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Unknown physical material map color '%s'"), *Pair.Key);
				return false;
			}
			if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::String)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("physical_material_map.%s must be a string"), *Pair.Key);
				return false;
			}
			UObject* Asset = nullptr;
			if (!LoadOptionalAsset(Pair.Value->AsString(), UPhysicalMaterial::StaticClass(), TEXT("NotPhysicalMaterial"), TEXT("Physical Material"), Asset, OutCode, OutError))
			{
				return false;
			}
			Out.bSlot[Slot->Color] = true;
			Out.Slots[Slot->Color] = Cast<UPhysicalMaterial>(Asset);
		}
		Out.bMap = true;
		return true;
	}

	void ApplyPhysEdit(
		UPhysicalMaterial*& PhysMaterial,
		UPhysicalMaterialMask*& PhysMaterialMask,
		UPhysicalMaterial** Map,
		const PhysEdit& Edit)
	{
		if (Edit.bMaterial)
		{
			PhysMaterial = Edit.Material;
		}
		if (Edit.bMask)
		{
			PhysMaterialMask = Edit.Mask;
		}
		if (Edit.bMap)
		{
			for (int32 Index = 0; Index < EPhysicalMaterialMaskColor::MAX; ++Index)
			{
				if (Edit.bSlot[Index])
				{
					Map[Index] = Edit.Slots[Index];
				}
			}
		}
	}

	struct MaterialSettings
	{
		bool bAny = false;
		bool bDomain = false;
		bool bBlend = false;
		bool bShading = false;
		bool bTwoSided = false;
		bool bClip = false;
		bool bUsages = false;
		bool bDecalBlend = false;
		bool bDecalResponse = false;
		bool bTranslucency = false;
		bool bScreenSpaceReflections = false;
		bool bContactShadows = false;
		bool bDisableDepthTest = false;
		bool bOutputVelocity = false;
		bool bCastShadowAsMasked = false;
		bool bDitheredLOD = false;
		bool bTangentSpaceNormal = false;
		bool bUseMaterialAttributes = false;
		bool bNumCustomizedUVs = false;
		bool bRefraction = false;
		bool bRefractionBias = false;
		bool bBlendableLocation = false;
		bool bBlendablePriority = false;
		bool bIsBlendable = false;
		bool bBlendableOutputAlpha = false;
		bool bExtraBool[static_cast<int32>(ExtraBool::Count)] = {};
		bool ExtraBool[static_cast<int32>(ExtraBool::Count)] = {};
		bool bExtraNumber[static_cast<int32>(ExtraNumber::Count)] = {};
		float ExtraNumber[static_cast<int32>(ExtraNumber::Count)] = {};
		bool bStencilCompare = false;
		bool bShadingRate = false;
		bool bStencilRef = false;
		bool bExtinction = false;
		bool bEditorCompositing = false;
		int32 Domain = 0;
		int32 Blend = 0;
		int32 Shading = MSM_DefaultLit;
		bool bTwoSidedValue = false;
		float Clip = 0.f;
		TArray<EMaterialUsage> Usages;
		int32 DecalBlend = 0;
		int32 DecalResponse = 0;
		int32 Translucency = 0;
		bool bScreenSpaceReflectionsValue = false;
		bool bContactShadowsValue = false;
		bool bDisableDepthTestValue = false;
		bool bOutputVelocityValue = false;
		bool bCastShadowAsMaskedValue = false;
		bool bDitheredLODValue = false;
		bool bTangentSpaceNormalValue = false;
		bool bUseMaterialAttributesValue = false;
		int32 NumCustomizedUVs = 0;
		int32 Refraction = 0;
		float RefractionBias = 0.f;
		int32 BlendableLocation = 0;
		int32 BlendablePriority = 0;
		bool bIsBlendableValue = false;
		bool bBlendableOutputAlphaValue = false;
		int32 StencilCompare = MSC_Less;
		int32 ShadingRate = MSR_1x1;
		int32 StencilRef = 0;
		FLinearColor Extinction = FLinearColor::White;
	};

	bool ReadOptionalEnum(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		const EnumEntry* Table,
		int32 Count,
		bool& bPresent,
		int32& OutValue,
		FString& OutError)
	{
		FString Text;
		if (!FUnrealMCPUtils::TryReadPresentString(Params, Key, bPresent, Text, OutError))
		{
			return false;
		}
		if (!bPresent)
		{
			return true;
		}
		if (!MatchEnum(Text, Table, Count, OutValue))
		{
			OutError = FString::Printf(TEXT("Unknown %s '%s'"), Key, *Text);
			return false;
		}
		return true;
	}

	bool ReadBoolSetting(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		bool& bPresent,
		bool& OutValue,
		MaterialSettings& Settings,
		FString& OutError)
	{
		if (!FUnrealMCPUtils::TryReadPresentBool(Params, Key, bPresent, OutValue, OutError))
		{
			return false;
		}
		if (bPresent)
		{
			Settings.bAny = true;
		}
		return true;
	}

	bool ReadLinearColor(const TSharedPtr<FJsonObject>& Params, FLinearColor& OutColor, FString& OutError);

	void SetExtraBool(UMaterial* Material, ExtraBool Key, bool bValue)
	{
		switch (Key)
		{
		case ExtraBool::SeparateTranslucency: Material->bEnableSeparateTranslucency = bValue; break;
		case ExtraBool::ResponsiveAA: Material->bEnableResponsiveAA = bValue; break;
		case ExtraBool::DitherOpacityMask: Material->DitherOpacityMask = bValue; break;
		case ExtraBool::AllowNegativeEmissiveColor: Material->bAllowNegativeEmissiveColor = bValue; break;
		case ExtraBool::MobileSeparateTranslucency: Material->bEnableMobileSeparateTranslucency = bValue; break;
		case ExtraBool::WriteOnlyAlpha: Material->bWriteOnlyAlpha = bValue; break;
		case ExtraBool::GenerateSphericalParticleNormals: Material->bGenerateSphericalParticleNormals = bValue; break;
		case ExtraBool::EmissiveDynamicAreaLighting: Material->bUseEmissiveForDynamicAreaLighting = bValue; break;
		case ExtraBool::BlockGI: Material->bBlockGI = bValue; break;
		case ExtraBool::AutomaticallySetUsage: Material->bAutomaticallySetUsageInEditor = bValue; break;
		case ExtraBool::FullyRough: Material->bFullyRough = bValue; break;
		case ExtraBool::UseFullPrecision: Material->bUseFullPrecision = bValue; break;
		case ExtraBool::UseLightmapDirectionality: Material->bUseLightmapDirectionality = bValue; break;
		case ExtraBool::UseAlphaToCoverage: Material->bUseAlphaToCoverage = bValue; break;
		case ExtraBool::PreintegratedGF: Material->bForwardRenderUsePreintegratedGFForSimpleIBL = bValue; break;
		case ExtraBool::HQForwardReflections: Material->bUseHQForwardReflections = bValue; break;
		case ExtraBool::BlendSkyLightCubemaps: Material->bForwardBlendsSkyLightCubemaps = bValue; break;
		case ExtraBool::PlanarForwardReflections: Material->bUsePlanarForwardReflections = bValue; break;
		case ExtraBool::NormalCurvatureToRoughness: Material->bNormalCurvatureToRoughness = bValue; break;
		case ExtraBool::AllowTranslucentCustomDepthWrites: Material->AllowTranslucentCustomDepthWrites = bValue; break;
		case ExtraBool::Wireframe: Material->Wireframe = bValue; break;
		case ExtraBool::WriteDepthToTranslucentMaterial: Material->WriteDepthToTranslucentMaterial = bValue; break;
		case ExtraBool::CastRayTracedShadows: Material->bCastRayTracedShadows = bValue; break;
		case ExtraBool::ApplyFogging: Material->bUseTranslucencyVertexFog = bValue; break;
		case ExtraBool::ApplyCloudFogging: Material->bApplyCloudFogging = bValue; break;
		case ExtraBool::IsSky: Material->bIsSky = bValue; break;
		case ExtraBool::ComputeFogPerPixel: Material->bComputeFogPerPixel = bValue; break;
		case ExtraBool::EnableStencilTest: Material->bEnableStencilTest = bValue; break;
		default: break;
		}
	}

	bool GetExtraBool(const UMaterial* Material, ExtraBool Key)
	{
		switch (Key)
		{
		case ExtraBool::SeparateTranslucency: return Material->bEnableSeparateTranslucency != 0;
		case ExtraBool::ResponsiveAA: return Material->bEnableResponsiveAA != 0;
		case ExtraBool::DitherOpacityMask: return Material->DitherOpacityMask != 0;
		case ExtraBool::AllowNegativeEmissiveColor: return Material->bAllowNegativeEmissiveColor != 0;
		case ExtraBool::MobileSeparateTranslucency: return Material->bEnableMobileSeparateTranslucency != 0;
		case ExtraBool::WriteOnlyAlpha: return Material->bWriteOnlyAlpha != 0;
		case ExtraBool::GenerateSphericalParticleNormals: return Material->bGenerateSphericalParticleNormals != 0;
		case ExtraBool::EmissiveDynamicAreaLighting: return Material->bUseEmissiveForDynamicAreaLighting != 0;
		case ExtraBool::BlockGI: return Material->bBlockGI != 0;
		case ExtraBool::AutomaticallySetUsage: return Material->bAutomaticallySetUsageInEditor != 0;
		case ExtraBool::FullyRough: return Material->bFullyRough != 0;
		case ExtraBool::UseFullPrecision: return Material->bUseFullPrecision != 0;
		case ExtraBool::UseLightmapDirectionality: return Material->bUseLightmapDirectionality != 0;
		case ExtraBool::UseAlphaToCoverage: return Material->bUseAlphaToCoverage != 0;
		case ExtraBool::PreintegratedGF: return Material->bForwardRenderUsePreintegratedGFForSimpleIBL != 0;
		case ExtraBool::HQForwardReflections: return Material->bUseHQForwardReflections != 0;
		case ExtraBool::BlendSkyLightCubemaps: return Material->bForwardBlendsSkyLightCubemaps != 0;
		case ExtraBool::PlanarForwardReflections: return Material->bUsePlanarForwardReflections != 0;
		case ExtraBool::NormalCurvatureToRoughness: return Material->bNormalCurvatureToRoughness != 0;
		case ExtraBool::AllowTranslucentCustomDepthWrites: return Material->AllowTranslucentCustomDepthWrites != 0;
		case ExtraBool::Wireframe: return Material->Wireframe != 0;
		case ExtraBool::WriteDepthToTranslucentMaterial: return Material->WriteDepthToTranslucentMaterial != 0;
		case ExtraBool::CastRayTracedShadows: return Material->bCastRayTracedShadows != 0;
		case ExtraBool::ApplyFogging: return Material->bUseTranslucencyVertexFog != 0;
		case ExtraBool::ApplyCloudFogging: return Material->bApplyCloudFogging != 0;
		case ExtraBool::IsSky: return Material->bIsSky != 0;
		case ExtraBool::ComputeFogPerPixel: return Material->bComputeFogPerPixel != 0;
		case ExtraBool::EnableStencilTest: return Material->bEnableStencilTest != 0;
		default: return false;
		}
	}

	float GetExtraNumber(const UMaterial* Material, ExtraNumber Key)
	{
		switch (Key)
		{
		case ExtraNumber::TranslucencyDirectionalLightingIntensity: return Material->TranslucencyDirectionalLightingIntensity;
		case ExtraNumber::TranslucentShadowDensityScale: return Material->TranslucentShadowDensityScale;
		case ExtraNumber::TranslucentSelfShadowDensityScale: return Material->TranslucentSelfShadowDensityScale;
		case ExtraNumber::TranslucentSelfShadowSecondDensityScale: return Material->TranslucentSelfShadowSecondDensityScale;
		case ExtraNumber::TranslucentSelfShadowSecondOpacity: return Material->TranslucentSelfShadowSecondOpacity;
		case ExtraNumber::TranslucentBackscatteringExponent: return Material->TranslucentBackscatteringExponent;
		case ExtraNumber::TranslucentShadowStartOffset: return Material->TranslucentShadowStartOffset;
		default: return 0.f;
		}
	}

	void SetExtraNumber(UMaterial* Material, ExtraNumber Key, float Value)
	{
		switch (Key)
		{
		case ExtraNumber::TranslucencyDirectionalLightingIntensity: Material->TranslucencyDirectionalLightingIntensity = Value; break;
		case ExtraNumber::TranslucentShadowDensityScale: Material->TranslucentShadowDensityScale = Value; break;
		case ExtraNumber::TranslucentSelfShadowDensityScale: Material->TranslucentSelfShadowDensityScale = Value; break;
		case ExtraNumber::TranslucentSelfShadowSecondDensityScale: Material->TranslucentSelfShadowSecondDensityScale = Value; break;
		case ExtraNumber::TranslucentSelfShadowSecondOpacity: Material->TranslucentSelfShadowSecondOpacity = Value; break;
		case ExtraNumber::TranslucentBackscatteringExponent: Material->TranslucentBackscatteringExponent = Value; break;
		case ExtraNumber::TranslucentShadowStartOffset: Material->TranslucentShadowStartOffset = Value; break;
		default: break;
		}
	}

	bool ReadMaterialSettings(
		const TSharedPtr<FJsonObject>& Params,
		const UMaterial* Material,
		MaterialSettings& Out,
		FString& OutError)
	{
		Out.Domain = Material->MaterialDomain;
		Out.Blend = Material->BlendMode;
		if (!ReadOptionalEnum(Params, TEXT("domain"), GDomains, UE_ARRAY_COUNT(GDomains), Out.bDomain, Out.Domain, OutError)
			|| !ReadOptionalEnum(Params, TEXT("blend_mode"), GBlendModes, UE_ARRAY_COUNT(GBlendModes), Out.bBlend, Out.Blend, OutError)
			|| !ReadOptionalEnum(Params, TEXT("shading_model"), GShadingModels, UE_ARRAY_COUNT(GShadingModels), Out.bShading, Out.Shading, OutError)
			|| !ReadOptionalEnum(Params, TEXT("decal_blend_mode"), GDecalBlendModes, UE_ARRAY_COUNT(GDecalBlendModes), Out.bDecalBlend, Out.DecalBlend, OutError)
			|| !ReadOptionalEnum(Params, TEXT("decal_response"), GDecalResponses, UE_ARRAY_COUNT(GDecalResponses), Out.bDecalResponse, Out.DecalResponse, OutError)
			|| !ReadOptionalEnum(Params, TEXT("translucency_lighting_mode"), GTranslucencyLightingModes, UE_ARRAY_COUNT(GTranslucencyLightingModes), Out.bTranslucency, Out.Translucency, OutError)
			|| !ReadOptionalEnum(Params, TEXT("refraction_mode"), GRefractionModes, UE_ARRAY_COUNT(GRefractionModes), Out.bRefraction, Out.Refraction, OutError)
			|| !ReadOptionalEnum(Params, TEXT("blendable_location"), GBlendableLocations, UE_ARRAY_COUNT(GBlendableLocations), Out.bBlendableLocation, Out.BlendableLocation, OutError)
			|| !ReadOptionalEnum(Params, TEXT("stencil_compare"), GStencilCompares, UE_ARRAY_COUNT(GStencilCompares), Out.bStencilCompare, Out.StencilCompare, OutError)
			|| !ReadOptionalEnum(Params, TEXT("shading_rate"), GShadingRates, UE_ARRAY_COUNT(GShadingRates), Out.bShadingRate, Out.ShadingRate, OutError))
		{
			return false;
		}
		Out.bAny = Out.bDomain || Out.bBlend || Out.bShading || Out.bDecalBlend || Out.bDecalResponse || Out.bTranslucency || Out.bRefraction || Out.bBlendableLocation || Out.bStencilCompare || Out.bShadingRate;
		if (!ReadBoolSetting(Params, TEXT("two_sided"), Out.bTwoSided, Out.bTwoSidedValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("screen_space_reflections"), Out.bScreenSpaceReflections, Out.bScreenSpaceReflectionsValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("contact_shadows"), Out.bContactShadows, Out.bContactShadowsValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("disable_depth_test"), Out.bDisableDepthTest, Out.bDisableDepthTestValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("output_translucent_velocity"), Out.bOutputVelocity, Out.bOutputVelocityValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("cast_dynamic_shadow_as_masked"), Out.bCastShadowAsMasked, Out.bCastShadowAsMaskedValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("dithered_lod_transition"), Out.bDitheredLOD, Out.bDitheredLODValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("tangent_space_normal"), Out.bTangentSpaceNormal, Out.bTangentSpaceNormalValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("use_material_attributes"), Out.bUseMaterialAttributes, Out.bUseMaterialAttributesValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("is_blendable"), Out.bIsBlendable, Out.bIsBlendableValue, Out, OutError)
			|| !ReadBoolSetting(Params, TEXT("blendable_output_alpha"), Out.bBlendableOutputAlpha, Out.bBlendableOutputAlphaValue, Out, OutError))
		{
			return false;
		}
		double Clip = Material->OpacityMaskClipValue;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("opacity_mask_clip_value"), Out.bClip, Clip, OutError))
		{
			return false;
		}
		Out.Clip = static_cast<float>(Clip);
		double RefractionBias = Material->RefractionDepthBias;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("refraction_depth_bias"), Out.bRefractionBias, RefractionBias, OutError))
		{
			return false;
		}
		Out.RefractionBias = static_cast<float>(RefractionBias);
		if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("num_customized_uvs"), Out.bNumCustomizedUVs, Out.NumCustomizedUVs, OutError)
			|| !FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("blendable_priority"), Out.bBlendablePriority, Out.BlendablePriority, OutError))
		{
			return false;
		}
		if (Out.bNumCustomizedUVs && Out.NumCustomizedUVs < 0)
		{
			OutError = TEXT("num_customized_uvs must be >= 0");
			return false;
		}
		if (Out.bClip || Out.bRefractionBias || Out.bNumCustomizedUVs || Out.bBlendablePriority)
		{
			Out.bAny = true;
		}
		const TArray<TSharedPtr<FJsonValue>>* UsageValues = nullptr;
		if (Params->HasField(TEXT("usages")))
		{
			if (!Params->TryGetArrayField(TEXT("usages"), UsageValues) || !UsageValues)
			{
				OutError = TEXT("usages must be an array");
				return false;
			}
			if (!UsageSupportsFlags(static_cast<EMaterialDomain>(Out.Domain)))
			{
				OutError = TEXT("Usage flags apply only to Surface, Deferred Decal, and Volume materials");
				return false;
			}
			for (const TSharedPtr<FJsonValue>& UsageValue : *UsageValues)
			{
				if (!UsageValue.IsValid() || UsageValue->Type != EJson::String)
				{
					OutError = TEXT("usages must be an array of strings");
					return false;
				}
				const FString UsageName = UsageValue->AsString();
				if (UsageName.Equals(TEXT("editor_compositing"), ESearchCase::IgnoreCase))
				{
					Out.bEditorCompositing = true;
					continue;
				}
				EMaterialUsage Usage = MATUSAGE_SkeletalMesh;
				if (!FindUsage(UsageName, Usage))
				{
					OutError = FString::Printf(TEXT("Unknown usage '%s'"), *UsageName);
					return false;
				}
				Out.Usages.Add(Usage);
			}
			Out.bUsages = true;
			Out.bAny = true;
		}
		for (const ExtraBoolSpec& Spec : GExtraBools)
		{
			bool bPresent = false;
			bool bValue = false;
			if (!FUnrealMCPUtils::TryReadPresentBool(Params, Spec.Name, bPresent, bValue, OutError))
			{
				return false;
			}
			if (bPresent)
			{
				const int32 Index = static_cast<int32>(Spec.Key);
				Out.bExtraBool[Index] = true;
				Out.ExtraBool[Index] = bValue;
				Out.bAny = true;
			}
		}
		for (const ExtraNumberSpec& Spec : GExtraNumbers)
		{
			bool bPresent = false;
			double Value = 0.0;
			if (!FUnrealMCPUtils::TryReadPresentNumber(Params, Spec.Name, bPresent, Value, OutError))
			{
				return false;
			}
			if (bPresent)
			{
				const int32 Index = static_cast<int32>(Spec.Key);
				Out.bExtraNumber[Index] = true;
				Out.ExtraNumber[Index] = static_cast<float>(Value);
				Out.bAny = true;
			}
		}
		if (!FUnrealMCPUtils::TryReadPresentInt(Params, TEXT("stencil_ref"), Out.bStencilRef, Out.StencilRef, OutError))
		{
			return false;
		}
		if (Out.bStencilRef && (Out.StencilRef < 0 || Out.StencilRef > 255))
		{
			OutError = TEXT("stencil_ref must be an integer from 0 to 255");
			return false;
		}
		if (Out.bStencilRef)
		{
			Out.bAny = true;
		}
		if (Params->HasField(TEXT("translucent_multiple_scattering_extinction")))
		{
			const TSharedPtr<FJsonObject> ColorObject = FUnrealMCPUtils::GetObjectParam(Params, TEXT("translucent_multiple_scattering_extinction"));
			if (!ColorObject.IsValid())
			{
				OutError = TEXT("translucent_multiple_scattering_extinction must be an object with r,g,b,a or x,y,z,w");
				return false;
			}
			TSharedPtr<FJsonObject> Wrapped = MakeShared<FJsonObject>();
			Wrapped->SetObjectField(TEXT("value"), ColorObject);
			if (!ReadLinearColor(Wrapped, Out.Extinction, OutError))
			{
				OutError.ReplaceInline(TEXT("value"), TEXT("translucent_multiple_scattering_extinction"));
				return false;
			}
			Out.bExtinction = true;
			Out.bAny = true;
		}
		return true;
	}

	bool ApplyMaterialSettings(UMaterial* Material, const MaterialSettings& Settings, FString& OutError)
	{
		if (Settings.bDomain)
		{
			Material->MaterialDomain = static_cast<EMaterialDomain>(Settings.Domain);
		}
		if (Settings.bBlend)
		{
			Material->BlendMode = static_cast<EBlendMode>(Settings.Blend);
		}
		if (Settings.bShading && !ApplyShadingModel(Material, static_cast<EMaterialShadingModel>(Settings.Shading)))
		{
			OutError = TEXT("Failed to set shading_model");
			return false;
		}
		if (Settings.bTwoSided)
		{
			Material->TwoSided = Settings.bTwoSidedValue;
		}
		if (Settings.bClip)
		{
			Material->OpacityMaskClipValue = Settings.Clip;
		}
		if (Settings.bUsages)
		{
			for (const UsageName& Usage : GUsages)
			{
				SetUsageFlag(Material, Usage.Usage, Settings.Usages.Contains(Usage.Usage));
			}
			Material->bUsedWithEditorCompositing = Settings.bEditorCompositing;
		}
		if (Settings.bDecalBlend)
		{
			Material->DecalBlendMode = static_cast<EDecalBlendMode>(Settings.DecalBlend);
		}
		if (Settings.bDecalResponse)
		{
			Material->MaterialDecalResponse = static_cast<EMaterialDecalResponse>(Settings.DecalResponse);
		}
		if (Settings.bTranslucency)
		{
			Material->TranslucencyLightingMode = static_cast<ETranslucencyLightingMode>(Settings.Translucency);
		}
		if (Settings.bScreenSpaceReflections)
		{
			Material->bScreenSpaceReflections = Settings.bScreenSpaceReflectionsValue;
		}
		if (Settings.bContactShadows)
		{
			Material->bContactShadows = Settings.bContactShadowsValue;
		}
		if (Settings.bDisableDepthTest)
		{
			Material->bDisableDepthTest = Settings.bDisableDepthTestValue;
		}
		if (Settings.bOutputVelocity)
		{
			Material->bOutputTranslucentVelocity = Settings.bOutputVelocityValue;
		}
		if (Settings.bCastShadowAsMasked)
		{
			Material->bCastDynamicShadowAsMasked = Settings.bCastShadowAsMaskedValue;
		}
		if (Settings.bDitheredLOD)
		{
			Material->DitheredLODTransition = Settings.bDitheredLODValue;
		}
		if (Settings.bTangentSpaceNormal)
		{
			Material->bTangentSpaceNormal = Settings.bTangentSpaceNormalValue;
		}
		if (Settings.bUseMaterialAttributes)
		{
			Material->bUseMaterialAttributes = Settings.bUseMaterialAttributesValue;
		}
		if (Settings.bNumCustomizedUVs)
		{
			Material->NumCustomizedUVs = Settings.NumCustomizedUVs;
		}
		if (Settings.bRefraction)
		{
			Material->RefractionMode = static_cast<ERefractionMode>(Settings.Refraction);
		}
		if (Settings.bRefractionBias)
		{
			Material->RefractionDepthBias = Settings.RefractionBias;
		}
		if (Settings.bBlendableLocation)
		{
			Material->BlendableLocation = static_cast<EBlendableLocation>(Settings.BlendableLocation);
		}
		if (Settings.bBlendablePriority)
		{
			Material->BlendablePriority = Settings.BlendablePriority;
		}
		if (Settings.bIsBlendable)
		{
			Material->bIsBlendable = Settings.bIsBlendableValue;
		}
		if (Settings.bBlendableOutputAlpha)
		{
			Material->BlendableOutputAlpha = Settings.bBlendableOutputAlphaValue;
		}
		for (const ExtraBoolSpec& Spec : GExtraBools)
		{
			const int32 Index = static_cast<int32>(Spec.Key);
			if (Settings.bExtraBool[Index])
			{
				SetExtraBool(Material, Spec.Key, Settings.ExtraBool[Index]);
			}
		}
		for (const ExtraNumberSpec& Spec : GExtraNumbers)
		{
			const int32 Index = static_cast<int32>(Spec.Key);
			if (Settings.bExtraNumber[Index])
			{
				SetExtraNumber(Material, Spec.Key, Settings.ExtraNumber[Index]);
			}
		}
		if (Settings.bStencilCompare)
		{
			Material->StencilCompare = static_cast<EMaterialStencilCompare>(Settings.StencilCompare);
		}
		if (Settings.bShadingRate)
		{
			Material->ShadingRate = static_cast<EMaterialShadingRate>(Settings.ShadingRate);
		}
		if (Settings.bStencilRef)
		{
			Material->StencilRefValue = static_cast<uint8>(Settings.StencilRef);
		}
		if (Settings.bExtinction)
		{
			Material->TranslucentMultipleScatteringExtinction = Settings.Extinction;
		}
		return true;
	}

	bool DisallowedInstanceSetting(const TSharedPtr<FJsonObject>& Params, FString& OutKey)
	{
		if (!Params.IsValid())
		{
			return false;
		}
		for (const auto& Pair : Params->Values)
		{
			bool bAllowed = false;
			for (const TCHAR* Key : GInstanceSettingKeys)
			{
				if (Pair.Key.Equals(Key, ESearchCase::CaseSensitive))
				{
					bAllowed = true;
					break;
				}
			}
			if (!bAllowed)
			{
				OutKey = Pair.Key;
				return true;
			}
		}
		return false;
	}

	TSharedPtr<FJsonObject> InfoJson(UObject* Asset)
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Asset->GetPathName());
		Payload->SetStringField(TEXT("name"), Asset->GetName());

		if (UMaterial* Material = Cast<UMaterial>(Asset))
		{
			Payload->SetStringField(TEXT("type"), TEXT("material"));
			Payload->SetStringField(TEXT("domain"), DomainToString(Material->MaterialDomain));
			Payload->SetStringField(TEXT("blend_mode"), BlendModeToString(Material->BlendMode));
			Payload->SetStringField(TEXT("shading_model"), PrimaryShadingModelName(Material));
			Payload->SetBoolField(TEXT("two_sided"), Material->TwoSided != 0);
			Payload->SetNumberField(TEXT("opacity_mask_clip_value"), Material->OpacityMaskClipValue);
			Payload->SetArrayField(TEXT("usages"), UsageArray(Material));
			AppendMaterialDetails(Payload, Material);
			AppendLightmass(Payload, Material, false);
			AppendSubsurface(Payload, Material, nullptr);
			Payload->SetNumberField(TEXT("expression_count"), Material->Expressions.Num());
			Payload->SetNumberField(TEXT("parameter_count"), CountGlobalParameters(Material));
			return Payload;
		}

		if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Asset))
		{
			Payload->SetStringField(TEXT("type"), TEXT("instance"));
			Payload->SetStringField(TEXT("parent"), Instance->Parent ? Instance->Parent->GetPathName() : FString());
			Payload->SetStringField(TEXT("blend_mode"), BlendModeToString(Instance->GetBlendMode()));
			Payload->SetStringField(TEXT("shading_model"), PrimaryShadingModelName(Instance));
			Payload->SetBoolField(TEXT("two_sided"), Instance->IsTwoSided());
			Payload->SetNumberField(TEXT("opacity_mask_clip_value"), Instance->GetOpacityMaskClipValue());
			Payload->SetBoolField(TEXT("dithered_lod_transition"), Instance->IsDitheredLODTransition());
			Payload->SetBoolField(TEXT("cast_dynamic_shadow_as_masked"), Instance->GetCastDynamicShadowAsMasked());
			if (UMaterial* Base = Instance->GetMaterial())
			{
				Payload->SetStringField(TEXT("domain"), DomainToString(Base->MaterialDomain));
				Payload->SetArrayField(TEXT("usages"), UsageArray(Base));
			}
			Payload->SetObjectField(TEXT("base_overrides"), BaseOverridesJson(Instance));
			AppendLightmass(Payload, Instance, true);
			AppendSubsurface(Payload, Instance, Instance);
			Payload->SetNumberField(TEXT("expression_count"), 0);
			Payload->SetNumberField(TEXT("parameter_count"), CountGlobalParameters(Instance));
			AppendPhysicalMaterial(Payload, Instance->PhysMaterial, Instance->PhysMaterialMask, Instance->PhysicalMaterialMap);
			return Payload;
		}

		if (UMaterialFunction* Function = Cast<UMaterialFunction>(Asset))
		{
			Payload->SetStringField(TEXT("type"), TEXT("function"));
			Payload->SetStringField(TEXT("description"), Function->Description);
			Payload->SetBoolField(TEXT("expose_to_library"), Function->bExposeToLibrary != 0);
			Payload->SetBoolField(TEXT("prefix_parameter_names"), Function->bPrefixParameterNames != 0);
			TArray<TSharedPtr<FJsonValue>> Categories;
			for (const FText& Category : Function->LibraryCategoriesText)
			{
				Categories.Add(MakeShared<FJsonValueString>(Category.ToString()));
			}
			Payload->SetArrayField(TEXT("library_categories"), Categories);
			Payload->SetNumberField(TEXT("expression_count"), Function->FunctionExpressions.Num());
			Payload->SetNumberField(TEXT("parameter_count"), 0);
		}
		return Payload;
	}

	void CollectParameterInfos(UMaterialInterface* Material, ParameterKind Kind, TArray<FMaterialParameterInfo>& OutInfos, TArray<FGuid>& OutIds)
	{
		switch (Kind)
		{
		case ParameterKind::Scalar: Material->GetAllScalarParameterInfo(OutInfos, OutIds); break;
		case ParameterKind::Vector: Material->GetAllVectorParameterInfo(OutInfos, OutIds); break;
		case ParameterKind::Texture: Material->GetAllTextureParameterInfo(OutInfos, OutIds); break;
		case ParameterKind::StaticSwitch: Material->GetAllStaticSwitchParameterInfo(OutInfos, OutIds); break;
		case ParameterKind::StaticComponentMask: Material->GetAllStaticComponentMaskParameterInfo(OutInfos, OutIds); break;
		case ParameterKind::Font: Material->GetAllFontParameterInfo(OutInfos, OutIds); break;
		case ParameterKind::RuntimeVirtualTexture: Material->GetAllRuntimeVirtualTextureParameterInfo(OutInfos, OutIds); break;
		}
	}

	const TCHAR* ParameterKindName(ParameterKind Kind)
	{
		switch (Kind)
		{
		case ParameterKind::Scalar: return TEXT("scalar");
		case ParameterKind::Vector: return TEXT("vector");
		case ParameterKind::Texture: return TEXT("texture");
		case ParameterKind::StaticSwitch: return TEXT("static_switch");
		case ParameterKind::StaticComponentMask: return TEXT("static_component_mask");
		case ParameterKind::Font: return TEXT("font");
		case ParameterKind::RuntimeVirtualTexture: return TEXT("runtime_virtual_texture");
		default: return TEXT("unknown");
		}
	}

	bool FindGlobalParameter(
		UMaterialInterface* Material,
		FName Name,
		ParameterKind Kind,
		FMaterialParameterInfo& OutInfo,
		FGuid& OutId,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates = nullptr)
	{
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		CollectParameterInfos(Material, Kind, Infos, Ids);
		int32 GlobalIndex = INDEX_NONE;
		bool bLayer = false;
		for (int32 Index = 0; Index < Infos.Num(); ++Index)
		{
			if (Infos[Index].Name != Name)
			{
				continue;
			}
			if (Infos[Index].Association == GlobalParameter)
			{
				GlobalIndex = Index;
				break;
			}
			bLayer = true;
		}
		if (GlobalIndex == INDEX_NONE)
		{
			if (bLayer)
			{
				OutCode = TEXT("LayerParameterNotSupported");
				OutError = FString::Printf(TEXT("Parameter '%s' is a layer or blend parameter"), *Name.ToString());
			}
			else
			{
				OutCode = TEXT("ParameterNotFound");
				TArray<FString> Names;
				for (const FMaterialParameterInfo& Info : Infos)
				{
					if (Info.Association == GlobalParameter)
					{
						Names.AddUnique(Info.Name.ToString());
					}
				}
				if (OutCandidates)
				{
					*OutCandidates = FUnrealMCPUtils::SuggestNameMatches(Names, Name.ToString());
				}
				OutError = FString::Printf(TEXT("Parameter '%s' was not found"), *Name.ToString())
					+ FUnrealMCPUtils::SuggestNames(Names, Name.ToString());
			}
			return false;
		}
		OutInfo = Infos[GlobalIndex];
		OutId = Ids.IsValidIndex(GlobalIndex) ? Ids[GlobalIndex] : FGuid();
		return true;
	}

	bool FindGlobalParameterAnyKind(
		UMaterialInterface* Material,
		FName Name,
		ParameterKind& OutKind,
		FMaterialParameterInfo& OutInfo,
		FGuid& OutId,
		FString& OutCode,
		FString& OutError,
		TArray<FString>* OutCandidates = nullptr)
	{
		bool bLayer = false;
		const ParameterKind Kinds[] = {
			ParameterKind::Scalar,
			ParameterKind::Vector,
			ParameterKind::Texture,
			ParameterKind::StaticSwitch,
			ParameterKind::StaticComponentMask,
			ParameterKind::Font,
			ParameterKind::RuntimeVirtualTexture};
		for (ParameterKind Kind : Kinds)
		{
			FString Code;
			FString Error;
			if (FindGlobalParameter(Material, Name, Kind, OutInfo, OutId, Code, Error))
			{
				OutKind = Kind;
				return true;
			}
			if (Code == TEXT("LayerParameterNotSupported"))
			{
				bLayer = true;
			}
		}
		if (bLayer)
		{
			OutCode = TEXT("LayerParameterNotSupported");
			OutError = FString::Printf(TEXT("Parameter '%s' is a layer or blend parameter"), *Name.ToString());
		}
		else
		{
			OutCode = TEXT("ParameterNotFound");
			TArray<FString> Names;
			for (ParameterKind Kind : Kinds)
			{
				TArray<FMaterialParameterInfo> Infos;
				TArray<FGuid> Ids;
				CollectParameterInfos(Material, Kind, Infos, Ids);
				for (const FMaterialParameterInfo& Info : Infos)
				{
					if (Info.Association == GlobalParameter)
					{
						Names.AddUnique(Info.Name.ToString());
					}
				}
			}
			if (OutCandidates)
			{
				*OutCandidates = FUnrealMCPUtils::SuggestNameMatches(Names, Name.ToString());
			}
			OutError = FString::Printf(TEXT("Parameter '%s' was not found"), *Name.ToString())
				+ FUnrealMCPUtils::SuggestNames(Names, Name.ToString());
		}
		return false;
	}

	FString StaticComponentMaskSource(UMaterialInterface* Material, FName Name)
	{
		if (!Material)
		{
			return FString();
		}
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Material->GetAllStaticComponentMaskParameterInfo(Infos, Ids);
		FGuid Guid;
		bool bFound = false;
		for (int32 Index = 0; Index < Infos.Num(); ++Index)
		{
			if (Infos[Index].Name == Name && Infos[Index].Association == GlobalParameter)
			{
				Guid = Ids.IsValidIndex(Index) ? Ids[Index] : FGuid();
				bFound = true;
				break;
			}
		}
		UMaterial* Base = bFound ? Material->GetMaterial() : nullptr;
		UMaterialExpression* Expression = Base ? Base->FindExpressionByGUID<UMaterialExpression>(Guid) : nullptr;
		return Expression && Expression->GetOuter() ? Expression->GetOuter()->GetPathName() : FString();
	}

	FString ParameterSource(UMaterialInterface* Material, ParameterKind Kind, FName Name)
	{
		if (Kind == ParameterKind::StaticComponentMask)
		{
			return StaticComponentMaskSource(Material, Name);
		}
		FSoftObjectPath Source;
		bool bFound = false;
		switch (Kind)
		{
		case ParameterKind::Scalar: bFound = UMaterialEditingLibrary::GetScalarParameterSource(Material, Name, Source); break;
		case ParameterKind::Vector: bFound = UMaterialEditingLibrary::GetVectorParameterSource(Material, Name, Source); break;
		case ParameterKind::Texture: bFound = UMaterialEditingLibrary::GetTextureParameterSource(Material, Name, Source); break;
		case ParameterKind::StaticSwitch: bFound = UMaterialEditingLibrary::GetStaticSwitchParameterSource(Material, Name, Source); break;
		case ParameterKind::Font:
		case ParameterKind::RuntimeVirtualTexture:
			{
				FMaterialParameterInfo Info;
				FGuid Guid;
				FString Code;
				FString Error;
				if (FindGlobalParameter(Material, Name, Kind, Info, Guid, Code, Error))
				{
					UMaterial* Base = Material->GetMaterial();
					UMaterialExpression* Expression = Base ? Base->FindExpressionByGUID<UMaterialExpression>(Guid) : nullptr;
					return Expression && Expression->GetOuter() ? Expression->GetOuter()->GetPathName() : FString();
				}
				break;
			}
		default: break;
		}
		return bFound ? Source.ToString() : FString();
	}

	TSharedPtr<FJsonObject> ParameterJson(UMaterialInterface* Material, ParameterKind Kind, const FMaterialParameterInfo& Info, const FGuid& ParameterGuid)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Info.Name.ToString());
		Json->SetStringField(TEXT("type"), ParameterKindName(Kind));
		Json->SetStringField(TEXT("source"), ParameterSource(Material, Kind, Info.Name));
		Json->SetStringField(TEXT("expression_id"), ParameterGuid.IsValid() ? ParameterGuid.ToString(EGuidFormats::DigitsWithHyphens) : FString());
		const FHashedMaterialParameterInfo Hashed(Info);
		FName Group = NAME_None;
		Material->GetGroupName(Hashed, Group);
		Json->SetStringField(TEXT("group"), Group.IsNone() ? FString() : Group.ToString());
		FString Description;
		Material->GetParameterDesc(Hashed, Description);
		Json->SetStringField(TEXT("description"), Description);
		int32 SortPriority = 0;
		Material->GetParameterSortPriority(Hashed, SortPriority);
		Json->SetNumberField(TEXT("sort_priority"), SortPriority);
		if (Kind == ParameterKind::Scalar)
		{
			float SliderMin = 0.f;
			float SliderMax = 0.f;
			if (Material->GetScalarParameterSliderMinMax(Hashed, SliderMin, SliderMax))
			{
				Json->SetNumberField(TEXT("slider_min"), SliderMin);
				Json->SetNumberField(TEXT("slider_max"), SliderMax);
			}
		}
		else if (Kind == ParameterKind::Vector)
		{
			bool bChannelMask = false;
			if (Material->IsVectorParameterUsedAsChannelMask(Hashed, bChannelMask))
			{
				Json->SetBoolField(TEXT("channel_mask"), bChannelMask);
			}
		}
		switch (Kind)
		{
		case ParameterKind::Scalar:
			{
				float Value = 0.f;
				const bool bOverridden = Material->GetScalarParameterValue(Hashed, Value, true);
				if (!bOverridden)
				{
					Material->GetScalarParameterValue(Hashed, Value, false);
				}
				Json->SetBoolField(TEXT("overridden"), bOverridden);
				Json->SetNumberField(TEXT("value"), Value);
				break;
			}
		case ParameterKind::Vector:
			{
				FLinearColor Value = FLinearColor::Black;
				const bool bOverridden = Material->GetVectorParameterValue(Hashed, Value, true);
				if (!bOverridden)
				{
					Material->GetVectorParameterValue(Hashed, Value, false);
				}
				Json->SetBoolField(TEXT("overridden"), bOverridden);
				Json->SetObjectField(TEXT("value"), FUnrealMCPUtils::ColorToJson(Value));
				break;
			}
		case ParameterKind::Texture:
			{
				UTexture* Value = nullptr;
				const bool bOverridden = Material->GetTextureParameterValue(Hashed, Value, true);
				if (!bOverridden)
				{
					Material->GetTextureParameterValue(Hashed, Value, false);
				}
				Json->SetBoolField(TEXT("overridden"), bOverridden);
				Json->SetStringField(TEXT("value"), Value ? Value->GetPathName() : FString());
				break;
			}
		case ParameterKind::StaticSwitch:
			{
				bool bValue = false;
				FGuid Guid;
				const bool bOverridden = Material->GetStaticSwitchParameterValue(Hashed, bValue, Guid, true, true);
				if (!bOverridden)
				{
					Material->GetStaticSwitchParameterValue(Hashed, bValue, Guid, false, true);
				}
				Json->SetBoolField(TEXT("overridden"), bOverridden);
				Json->SetBoolField(TEXT("value"), bValue);
				break;
			}
		case ParameterKind::StaticComponentMask:
			{
				bool bR = false;
				bool bG = false;
				bool bB = false;
				bool bA = false;
				FGuid Guid;
				const bool bOverridden = Material->GetStaticComponentMaskParameterValue(Hashed, bR, bG, bB, bA, Guid, true, true);
				if (!bOverridden)
				{
					Material->GetStaticComponentMaskParameterValue(Hashed, bR, bG, bB, bA, Guid, false, true);
				}
				Json->SetBoolField(TEXT("overridden"), bOverridden);
				TSharedPtr<FJsonObject> Value = MakeShared<FJsonObject>();
				Value->SetBoolField(TEXT("r"), bR);
				Value->SetBoolField(TEXT("g"), bG);
				Value->SetBoolField(TEXT("b"), bB);
				Value->SetBoolField(TEXT("a"), bA);
				Json->SetObjectField(TEXT("value"), Value);
				break;
			}
		case ParameterKind::Font:
			{
				UFont* Font = nullptr;
				int32 Page = 0;
				const bool bOverridden = Material->GetFontParameterValue(Hashed, Font, Page, true);
				if (!bOverridden)
				{
					Material->GetFontParameterValue(Hashed, Font, Page, false);
				}
				Json->SetBoolField(TEXT("overridden"), bOverridden);
				TSharedPtr<FJsonObject> Value = MakeShared<FJsonObject>();
				Value->SetStringField(TEXT("font"), Font ? Font->GetPathName() : FString());
				Value->SetNumberField(TEXT("page"), Page);
				Json->SetObjectField(TEXT("value"), Value);
				break;
			}
		case ParameterKind::RuntimeVirtualTexture:
			{
				URuntimeVirtualTexture* Value = nullptr;
				const bool bOverridden = Material->GetRuntimeVirtualTextureParameterValue(Hashed, Value, true);
				if (!bOverridden)
				{
					Material->GetRuntimeVirtualTextureParameterValue(Hashed, Value, false);
				}
				Json->SetBoolField(TEXT("overridden"), bOverridden);
				Json->SetStringField(TEXT("value"), Value ? Value->GetPathName() : FString());
				break;
			}
		default:
			break;
		}
		return Json;
	}

	TSharedPtr<FJsonObject> ParameterListJson(UMaterialInterface* Material, int32 Offset = 0, int32 Limit = 0, int32* OutTotal = nullptr, const FUnrealMCPJsonFieldSet* Fields = nullptr)
	{
		TArray<TSharedPtr<FJsonValue>> Parameters;
		int32 Total = 0;
		const ParameterKind Kinds[] = {
			ParameterKind::Scalar,
			ParameterKind::Vector,
			ParameterKind::Texture,
			ParameterKind::StaticSwitch,
			ParameterKind::StaticComponentMask,
			ParameterKind::Font,
			ParameterKind::RuntimeVirtualTexture};
		for (ParameterKind Kind : Kinds)
		{
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Ids;
			CollectParameterInfos(Material, Kind, Infos, Ids);
			TSet<FName> Seen;
			for (int32 Index = 0; Index < Infos.Num(); ++Index)
			{
				const FMaterialParameterInfo& Info = Infos[Index];
				if (Info.Association != GlobalParameter || Seen.Contains(Info.Name))
				{
					continue;
				}
				Seen.Add(Info.Name);
				const int32 Position = Total++;
				if (Position < Offset || (Limit > 0 && Position >= Offset + Limit))
				{
					continue;
				}
				const FGuid ParameterGuid = Ids.IsValidIndex(Index) ? Ids[Index] : FGuid();
				TSharedPtr<FJsonObject> Row = ParameterJson(Material, Kind, Info, ParameterGuid);
				Parameters.Add(MakeShared<FJsonValueObject>(
					Fields ? FUnrealMCPUtils::ProjectObject(Row, *Fields) : Row));
			}
		}
		if (OutTotal)
		{
			*OutTotal = Total;
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Material->GetPathName());
		Payload->SetArrayField(TEXT("parameters"), Parameters);
		Payload->SetNumberField(TEXT("count"), Parameters.Num());
		return Payload;
	}

	FString ParameterDefinedElsewhere(UMaterial* Material, ParameterKind Kind, FName Name)
	{
		const FString Source = ParameterSource(Material, Kind, Name);
		if (Source.IsEmpty())
		{
			return FString::Printf(TEXT("Parameter '%s' was not found"), *Name.ToString());
		}
		return FString::Printf(TEXT("Parameter '%s' is defined on %s"), *Name.ToString(), *Source);
	}

	FUnrealMCPResult ParameterDefinedElsewhereError(
		UMaterial* Material,
		ParameterKind Kind,
		FName Name)
	{
		const FString Source = ParameterSource(Material, Kind, Name);
		TSharedPtr<FJsonObject> Details = FUnrealMCPUtils::NotFoundDetails(
			TEXT("parameter"),
			Name.ToString(),
			TArray<FString>());
		if (!Source.IsEmpty())
		{
			Details->SetStringField(TEXT("defined_on"), Source);
		}
		return FUnrealMCPResult::Error(
			Source.IsEmpty() ? TEXT("ParameterNotFound") : TEXT("ParameterDefinedOnParent"),
			ParameterDefinedElsewhere(Material, Kind, Name),
			Details);
	}

	bool ReadLinearColor(const TSharedPtr<FJsonObject>& Params, FLinearColor& OutColor, FString& OutError)
	{
		const TSharedPtr<FJsonObject> Value = FUnrealMCPUtils::GetObjectParam(Params, TEXT("value"));
		if (!Value.IsValid())
		{
			OutError = TEXT("value must be an object with r,g,b,a or x,y,z,w");
			return false;
		}
		auto Component = [&Value](const TCHAR* Primary, const TCHAR* Alias, float DefaultValue) -> float
		{
			if (Value->HasField(Primary))
			{
				return static_cast<float>(Value->GetNumberField(Primary));
			}
			if (Value->HasField(Alias))
			{
				return static_cast<float>(Value->GetNumberField(Alias));
			}
			return DefaultValue;
		};
		if (!Value->HasField(TEXT("r")) && !Value->HasField(TEXT("x")))
		{
			OutError = TEXT("value.r or value.x is required");
			return false;
		}
		OutColor.R = Component(TEXT("r"), TEXT("x"), 0.f);
		OutColor.G = Component(TEXT("g"), TEXT("y"), 0.f);
		OutColor.B = Component(TEXT("b"), TEXT("z"), 0.f);
		OutColor.A = Component(TEXT("a"), TEXT("w"), 1.f);
		return true;
	}

	FName RequiredName(const TSharedPtr<FJsonObject>& Params, FString& OutError)
	{
		const FString Name = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
		if (Name.IsEmpty())
		{
			OutError = TEXT("name is required");
			return NAME_None;
		}
		return FName(*Name);
	}

	bool ClearStaticSwitchOverride(UMaterialInstanceConstant* Instance, FName Name)
	{
		FStaticParameterSet Parameters = Instance->GetStaticParameters();
		bool bChanged = false;
		for (FStaticSwitchParameter& Parameter : Parameters.StaticSwitchParameters)
		{
			if (Parameter.ParameterInfo.Name == Name && Parameter.ParameterInfo.Association == GlobalParameter && Parameter.bOverride)
			{
				Parameter.bOverride = false;
				bChanged = true;
			}
		}
		if (bChanged)
		{
			Instance->UpdateStaticPermutation(Parameters);
		}
		return bChanged;
	}

	bool ClearStaticComponentMaskOverride(UMaterialInstanceConstant* Instance, FName Name)
	{
		FStaticParameterSet Parameters = Instance->GetStaticParameters();
		bool bChanged = false;
		for (FStaticComponentMaskParameter& Parameter : Parameters.StaticComponentMaskParameters)
		{
			if (Parameter.ParameterInfo.Name == Name && Parameter.ParameterInfo.Association == GlobalParameter && Parameter.bOverride)
			{
				Parameter.bOverride = false;
				bChanged = true;
			}
		}
		if (bChanged)
		{
			Instance->UpdateStaticPermutation(Parameters);
		}
		return bChanged;
	}

	void ClearAllStaticSwitchOverrides(UMaterialInstanceConstant* Instance)
	{
		FStaticParameterSet Parameters = Instance->GetStaticParameters();
		bool bChanged = false;
		for (FStaticSwitchParameter& Parameter : Parameters.StaticSwitchParameters)
		{
			if (Parameter.ParameterInfo.Association == GlobalParameter && Parameter.bOverride)
			{
				Parameter.bOverride = false;
				bChanged = true;
			}
		}
		for (FStaticComponentMaskParameter& Parameter : Parameters.StaticComponentMaskParameters)
		{
			if (Parameter.ParameterInfo.Association == GlobalParameter && Parameter.bOverride)
			{
				Parameter.bOverride = false;
				bChanged = true;
			}
		}
		if (bChanged)
		{
			Instance->UpdateStaticPermutation(Parameters);
		}
	}

	TSharedPtr<FJsonObject> PropertyInputJson(UMaterial* Material, EMaterialProperty Property)
	{
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("property"), PropertyPinName(Property));
		FExpressionInput* Input = Material->GetExpressionInputForProperty(Property);
		const bool bConnected = Input && Input->Expression;
		Json->SetStringField(TEXT("expression_id"), bConnected ? ExpressionId(Input->Expression) : FString());
		Json->SetNumberField(TEXT("output_index"), bConnected ? Input->OutputIndex : -1);
		return Json;
	}

	TSharedPtr<FJsonObject> PropertyInputListJson(UMaterial* Material)
	{
		TArray<TSharedPtr<FJsonValue>> Inputs;
		for (const PropertyPin& Pin : GPropertyPins)
		{
			if (Material->GetExpressionInputForProperty(Pin.Property))
			{
				Inputs.Add(MakeShared<FJsonValueObject>(PropertyInputJson(Material, Pin.Property)));
			}
		}
		for (int32 Index = 0; Index <= 7; ++Index)
		{
			const EMaterialProperty Property = static_cast<EMaterialProperty>(MP_CustomizedUVs0 + Index);
			if (Material->GetExpressionInputForProperty(Property))
			{
				Inputs.Add(MakeShared<FJsonValueObject>(PropertyInputJson(Material, Property)));
			}
		}
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Material->GetPathName());
		Payload->SetArrayField(TEXT("inputs"), Inputs);
		Payload->SetNumberField(TEXT("count"), Inputs.Num());
		return Payload;
	}

	enum class JsonPresence : uint8
	{
		Missing,
		Null,
		Value
	};

	JsonPresence ReadPresence(const TSharedPtr<FJsonObject>& Object, const TCHAR* Key)
	{
		if (!Object.IsValid() || !Object->HasField(Key))
		{
			return JsonPresence::Missing;
		}
		const TSharedPtr<FJsonValue> Field = Object->TryGetField(Key);
		if (!Field.IsValid() || Field->Type == EJson::Null)
		{
			return JsonPresence::Null;
		}
		return JsonPresence::Value;
	}

	bool ReadClears(const TSharedPtr<FJsonObject>& Params, bool bInstance, TSet<FString>& OutClears, FString& OutError)
	{
		if (!Params->HasField(TEXT("clear_overrides")))
		{
			return true;
		}
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params->TryGetArrayField(TEXT("clear_overrides"), Values) || !Values)
		{
			OutError = TEXT("clear_overrides must be an array of strings");
			return false;
		}
		if (!bInstance && Values->Num() > 0)
		{
			OutError = TEXT("clear_overrides applies only to a Material Instance Constant");
			return false;
		}
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			if (!Value.IsValid() || Value->Type != EJson::String)
			{
				OutError = TEXT("clear_overrides must be an array of strings");
				return false;
			}
			const FString Name = Value->AsString();
			bool bKnown = false;
			for (const TCHAR* Candidate : GClearOverrideNames)
			{
				if (Name.Equals(Candidate, ESearchCase::IgnoreCase))
				{
					OutClears.Add(Candidate);
					bKnown = true;
					break;
				}
			}
			if (!bKnown)
			{
				OutError = FString::Printf(TEXT("Unknown override '%s'"), *Name);
				return false;
			}
		}
		return true;
	}

	bool ReadOverrideEnum(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		const TSet<FString>& Clears,
		const EnumEntry* Table,
		int32 Count,
		bool& bSet,
		bool& bClear,
		int32& OutValue,
		FString& OutError)
	{
		const bool bListed = Clears.Contains(Key);
		const JsonPresence Presence = ReadPresence(Object, Key);
		if (Presence == JsonPresence::Value && bListed)
		{
			OutError = FString::Printf(TEXT("%s is both set and cleared"), Key);
			return false;
		}
		if (Presence == JsonPresence::Null || (Presence == JsonPresence::Missing && bListed))
		{
			bClear = true;
			return true;
		}
		if (Presence == JsonPresence::Missing)
		{
			return true;
		}
		bool bPresent = false;
		if (!ReadOptionalEnum(Object, Key, Table, Count, bPresent, OutValue, OutError))
		{
			return false;
		}
		bSet = bPresent;
		return true;
	}

	bool ReadOverrideBool(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		const FString& ClearName,
		const TSet<FString>& Clears,
		bool bAllowNull,
		bool& bSet,
		bool& bClear,
		bool& OutValue,
		FString& OutError)
	{
		const bool bListed = Clears.Contains(ClearName);
		const JsonPresence Presence = ReadPresence(Object, Key);
		if (Presence == JsonPresence::Value && bListed)
		{
			OutError = FString::Printf(TEXT("%s is both set and cleared"), *ClearName);
			return false;
		}
		if (Presence == JsonPresence::Null)
		{
			if (!bAllowNull)
			{
				OutError = FString::Printf(TEXT("%s cannot be null on a Material"), *ClearName);
				return false;
			}
			bClear = true;
			return true;
		}
		if (Presence == JsonPresence::Missing)
		{
			bClear = bListed;
			return true;
		}
		if (!FUnrealMCPUtils::TryReadPresentBool(Object, Key, bSet, OutValue, OutError))
		{
			return false;
		}
		return true;
	}

	bool ReadOverrideNumber(
		const TSharedPtr<FJsonObject>& Object,
		const TCHAR* Key,
		const FString& ClearName,
		const TSet<FString>& Clears,
		bool bAllowNull,
		bool bRange,
		float Min,
		float Max,
		bool& bSet,
		bool& bClear,
		float& OutValue,
		FString& OutError)
	{
		const bool bListed = Clears.Contains(ClearName);
		const JsonPresence Presence = ReadPresence(Object, Key);
		if (Presence == JsonPresence::Value && bListed)
		{
			OutError = FString::Printf(TEXT("%s is both set and cleared"), *ClearName);
			return false;
		}
		if (Presence == JsonPresence::Null)
		{
			if (!bAllowNull)
			{
				OutError = FString::Printf(TEXT("%s cannot be null on a Material"), *ClearName);
				return false;
			}
			bClear = true;
			return true;
		}
		if (Presence == JsonPresence::Missing)
		{
			bClear = bListed;
			return true;
		}
		bool bPresent = false;
		double Number = 0.0;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Object, Key, bPresent, Number, OutError))
		{
			return false;
		}
		if (bRange && (Number < Min || Number > Max))
		{
			OutError = FString::Printf(TEXT("%s must be from %g to %g"), *ClearName, Min, Max);
			return false;
		}
		bSet = bPresent;
		OutValue = static_cast<float>(Number);
		return true;
	}

	struct BaseEdit
	{
		bool bBlendSet = false;
		bool bBlendClear = false;
		int32 Blend = BLEND_Opaque;
		bool bShadingSet = false;
		bool bShadingClear = false;
		int32 Shading = MSM_DefaultLit;
		bool bTwoSidedSet = false;
		bool bTwoSidedClear = false;
		bool bTwoSided = false;
		bool bClipSet = false;
		bool bClipClear = false;
		float Clip = 0.3333f;
		bool bDitherSet = false;
		bool bDitherClear = false;
		bool bDither = false;
		bool bCastSet = false;
		bool bCastClear = false;
		bool bCast = false;

		bool HasAny() const
		{
			return bBlendSet || bBlendClear || bShadingSet || bShadingClear || bTwoSidedSet || bTwoSidedClear
				|| bClipSet || bClipClear || bDitherSet || bDitherClear || bCastSet || bCastClear;
		}
	};

	struct CommonEdit
	{
		bool bSubsurface = false;
		bool bClearSubsurface = false;
		USubsurfaceProfile* Subsurface = nullptr;
		bool bEmissive = false;
		bool bClearEmissive = false;
		float Emissive = 1.f;
		bool bDiffuse = false;
		bool bClearDiffuse = false;
		float Diffuse = 1.f;
		bool bExport = false;
		bool bClearExport = false;
		float ExportScale = 1.f;
		bool bLightmassCast = false;
		bool bClearLightmassCast = false;
		bool bLightmassCastValue = false;

		bool HasAny() const
		{
			return bSubsurface || bClearSubsurface || bEmissive || bClearEmissive || bDiffuse || bClearDiffuse
				|| bExport || bClearExport || bLightmassCast || bClearLightmassCast;
		}
	};

	bool ReadBaseEdit(const TSharedPtr<FJsonObject>& Params, const TSet<FString>& Clears, BaseEdit& Out, FString& OutError)
	{
		if (!ReadOverrideEnum(Params, TEXT("blend_mode"), Clears, GBlendModes, UE_ARRAY_COUNT(GBlendModes), Out.bBlendSet, Out.bBlendClear, Out.Blend, OutError)
			|| !ReadOverrideEnum(Params, TEXT("shading_model"), Clears, GShadingModels, UE_ARRAY_COUNT(GShadingModels), Out.bShadingSet, Out.bShadingClear, Out.Shading, OutError)
			|| !ReadOverrideBool(Params, TEXT("two_sided"), TEXT("two_sided"), Clears, true, Out.bTwoSidedSet, Out.bTwoSidedClear, Out.bTwoSided, OutError)
			|| !ReadOverrideBool(Params, TEXT("dithered_lod_transition"), TEXT("dithered_lod_transition"), Clears, true, Out.bDitherSet, Out.bDitherClear, Out.bDither, OutError)
			|| !ReadOverrideBool(Params, TEXT("cast_dynamic_shadow_as_masked"), TEXT("cast_dynamic_shadow_as_masked"), Clears, true, Out.bCastSet, Out.bCastClear, Out.bCast, OutError)
			|| !ReadOverrideNumber(Params, TEXT("opacity_mask_clip_value"), TEXT("opacity_mask_clip_value"), Clears, true, false, 0.f, 0.f, Out.bClipSet, Out.bClipClear, Out.Clip, OutError))
		{
			return false;
		}
		return true;
	}

	bool ReadCommonEdit(
		const TSharedPtr<FJsonObject>& Params,
		bool bInstance,
		const TSet<FString>& Clears,
		CommonEdit& Out,
		FString& OutCode,
		FString& OutError)
	{
		const bool bListedSubsurface = Clears.Contains(TEXT("subsurface_profile"));
		const JsonPresence SubsurfacePresence = ReadPresence(Params, TEXT("subsurface_profile"));
		if (SubsurfacePresence == JsonPresence::Value && bListedSubsurface)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("subsurface_profile is both set and cleared");
			return false;
		}
		FString SubsurfacePath;
		bool bSubsurfaceText = false;
		if (SubsurfacePresence == JsonPresence::Value)
		{
			if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("subsurface_profile"), bSubsurfaceText, SubsurfacePath, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
		}
		const bool bClearSubsurface = bListedSubsurface || SubsurfacePresence == JsonPresence::Null || (bSubsurfaceText && SubsurfacePath.IsEmpty());
		if (bClearSubsurface)
		{
			if (bInstance)
			{
				Out.bClearSubsurface = true;
			}
			else
			{
				Out.bSubsurface = true;
				Out.Subsurface = nullptr;
			}
		}
		else if (bSubsurfaceText)
		{
			UObject* ProfileAsset = nullptr;
			if (!LoadOptionalAsset(SubsurfacePath, USubsurfaceProfile::StaticClass(), TEXT("NotSubsurfaceProfile"), TEXT("Subsurface Profile"), ProfileAsset, OutCode, OutError))
			{
				return false;
			}
			Out.bSubsurface = true;
			Out.Subsurface = Cast<USubsurfaceProfile>(ProfileAsset);
		}

		if (!Params->HasField(TEXT("lightmass")))
		{
			if (!ReadOverrideNumber(nullptr, TEXT("emissive_boost"), TEXT("lightmass.emissive_boost"), Clears, bInstance, false, 0.f, 0.f, Out.bEmissive, Out.bClearEmissive, Out.Emissive, OutError)
				|| !ReadOverrideNumber(nullptr, TEXT("diffuse_boost"), TEXT("lightmass.diffuse_boost"), Clears, bInstance, false, 0.f, 0.f, Out.bDiffuse, Out.bClearDiffuse, Out.Diffuse, OutError)
				|| !ReadOverrideNumber(nullptr, TEXT("export_resolution_scale"), TEXT("lightmass.export_resolution_scale"), Clears, bInstance, true, 0.1f, 10.f, Out.bExport, Out.bClearExport, Out.ExportScale, OutError)
				|| !ReadOverrideBool(nullptr, TEXT("cast_shadow_as_masked"), TEXT("lightmass.cast_shadow_as_masked"), Clears, bInstance, Out.bLightmassCast, Out.bClearLightmassCast, Out.bLightmassCastValue, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			return true;
		}

		const TSharedPtr<FJsonObject> Lightmass = FUnrealMCPUtils::GetObjectParam(Params, TEXT("lightmass"));
		if (!Lightmass.IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("lightmass must be an object");
			return false;
		}
		if (Lightmass->Values.Num() == 0)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("lightmass requires at least one setting");
			return false;
		}
		for (const auto& Pair : Lightmass->Values)
		{
			if (!Pair.Key.Equals(TEXT("emissive_boost")) && !Pair.Key.Equals(TEXT("diffuse_boost"))
				&& !Pair.Key.Equals(TEXT("export_resolution_scale")) && !Pair.Key.Equals(TEXT("cast_shadow_as_masked")))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Unknown lightmass setting '%s'"), *Pair.Key);
				return false;
			}
		}
		if (!ReadOverrideNumber(Lightmass, TEXT("emissive_boost"), TEXT("lightmass.emissive_boost"), Clears, bInstance, false, 0.f, 0.f, Out.bEmissive, Out.bClearEmissive, Out.Emissive, OutError)
			|| !ReadOverrideNumber(Lightmass, TEXT("diffuse_boost"), TEXT("lightmass.diffuse_boost"), Clears, bInstance, false, 0.f, 0.f, Out.bDiffuse, Out.bClearDiffuse, Out.Diffuse, OutError)
			|| !ReadOverrideNumber(Lightmass, TEXT("export_resolution_scale"), TEXT("lightmass.export_resolution_scale"), Clears, bInstance, true, 0.1f, 10.f, Out.bExport, Out.bClearExport, Out.ExportScale, OutError)
			|| !ReadOverrideBool(Lightmass, TEXT("cast_shadow_as_masked"), TEXT("lightmass.cast_shadow_as_masked"), Clears, bInstance, Out.bLightmassCast, Out.bClearLightmassCast, Out.bLightmassCastValue, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		return true;
	}

	void ApplyCommonEdit(UMaterialInterface* Material, UMaterialInstance* Instance, const CommonEdit& Edit)
	{
		if (Edit.bClearSubsurface && Instance)
		{
			Instance->bOverrideSubsurfaceProfile = false;
		}
		else if (Edit.bSubsurface)
		{
			Material->SubsurfaceProfile = Edit.Subsurface;
			if (Instance)
			{
				Instance->bOverrideSubsurfaceProfile = true;
			}
		}
		if (Edit.bEmissive)
		{
			Material->SetEmissiveBoost(Edit.Emissive);
			if (Instance)
			{
				Instance->SetOverrideEmissiveBoost(true);
			}
		}
		else if (Edit.bClearEmissive && Instance)
		{
			Instance->SetOverrideEmissiveBoost(false);
		}
		if (Edit.bDiffuse)
		{
			Material->SetDiffuseBoost(Edit.Diffuse);
			if (Instance)
			{
				Instance->SetOverrideDiffuseBoost(true);
			}
		}
		else if (Edit.bClearDiffuse && Instance)
		{
			Instance->SetOverrideDiffuseBoost(false);
		}
		if (Edit.bExport)
		{
			Material->SetExportResolutionScale(Edit.ExportScale);
			if (Instance)
			{
				Instance->SetOverrideExportResolutionScale(true);
			}
		}
		else if (Edit.bClearExport && Instance)
		{
			Instance->SetOverrideExportResolutionScale(false);
		}
		if (Edit.bLightmassCast)
		{
			Material->SetCastShadowAsMasked(Edit.bLightmassCastValue);
			if (Instance)
			{
				Instance->SetOverrideCastShadowAsMasked(true);
			}
		}
		else if (Edit.bClearLightmassCast && Instance)
		{
			Instance->SetOverrideCastShadowAsMasked(false);
		}
	}

	void ApplyBaseEdit(UMaterialInstanceConstant* Instance, const BaseEdit& Edit)
	{
		if (!Edit.HasAny())
		{
			return;
		}
		FMaterialInstanceBasePropertyOverrides Overrides = Instance->BasePropertyOverrides;
		if (Edit.bBlendClear)
		{
			Overrides.bOverride_BlendMode = false;
		}
		if (Edit.bBlendSet)
		{
			Overrides.bOverride_BlendMode = true;
			Overrides.BlendMode = static_cast<EBlendMode>(Edit.Blend);
		}
		if (Edit.bShadingClear)
		{
			Overrides.bOverride_ShadingModel = false;
		}
		if (Edit.bShadingSet)
		{
			Overrides.bOverride_ShadingModel = true;
			Overrides.ShadingModel = static_cast<EMaterialShadingModel>(Edit.Shading);
		}
		if (Edit.bTwoSidedClear)
		{
			Overrides.bOverride_TwoSided = false;
		}
		if (Edit.bTwoSidedSet)
		{
			Overrides.bOverride_TwoSided = true;
			Overrides.TwoSided = Edit.bTwoSided;
		}
		if (Edit.bClipClear)
		{
			Overrides.bOverride_OpacityMaskClipValue = false;
		}
		if (Edit.bClipSet)
		{
			Overrides.bOverride_OpacityMaskClipValue = true;
			Overrides.OpacityMaskClipValue = Edit.Clip;
		}
		if (Edit.bDitherClear)
		{
			Overrides.bOverride_DitheredLODTransition = false;
		}
		if (Edit.bDitherSet)
		{
			Overrides.bOverride_DitheredLODTransition = true;
			Overrides.DitheredLODTransition = Edit.bDither;
		}
		if (Edit.bCastClear)
		{
			Overrides.bOverride_CastDynamicShadowAsMasked = false;
		}
		if (Edit.bCastSet)
		{
			Overrides.bOverride_CastDynamicShadowAsMasked = true;
			Overrides.bCastDynamicShadowAsMasked = Edit.bCast;
		}
		Instance->UpdateStaticPermutation(Instance->GetStaticParameters(), Overrides);
	}
}

FUnrealMCPResult FUnrealMCPMaterialHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("create_instance")) return HandleCreateInstance(Params);
	if (Method == TEXT("create_function")) return HandleCreateFunction(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("set_settings")) return HandleSetSettings(Params);
	if (Method == TEXT("set_function_settings")) return HandleSetFunctionSettings(Params);
	if (Method == TEXT("recompile")) return HandleRecompile(Params);
	if (Method == TEXT("list_parameters")) return HandleListParameters(Params);
	if (Method == TEXT("set_scalar")) return HandleSetScalar(Params);
	if (Method == TEXT("set_vector")) return HandleSetVector(Params);
	if (Method == TEXT("set_texture")) return HandleSetTexture(Params);
	if (Method == TEXT("set_static_switch")) return HandleSetStaticSwitch(Params);
	if (Method == TEXT("set_static_component_mask")) return HandleSetStaticComponentMask(Params);
	if (Method == TEXT("set_font")) return HandleSetFont(Params);
	if (Method == TEXT("set_runtime_virtual_texture")) return HandleSetRuntimeVirtualTexture(Params);
	if (Method == TEXT("get_statistics")) return HandleGetStatistics(Params);
	if (Method == TEXT("clear_parameter")) return HandleClearParameter(Params);
	if (Method == TEXT("clear_parameters")) return HandleClearParameters(Params);
	if (Method == TEXT("set_parent")) return HandleSetParent(Params);
	if (Method == TEXT("list_expressions")) return HandleListExpressions(Params);
	if (Method == TEXT("get_expression")) return HandleGetExpression(Params);
	if (Method == TEXT("add_expression")) return HandleAddExpression(Params);
	if (Method == TEXT("remove_expression")) return HandleRemoveExpression(Params);
	if (Method == TEXT("set_expression")) return HandleSetExpression(Params);
	if (Method == TEXT("connect")) return HandleConnect(Params);
	if (Method == TEXT("connect_property")) return HandleConnectProperty(Params);
	if (Method == TEXT("disconnect")) return HandleDisconnect(Params);
	if (Method == TEXT("list_property_inputs")) return HandleListPropertyInputs(Params);
	if (Method == TEXT("list_function_inputs")) return HandleListFunctionInputs(Params);
	if (Method == TEXT("get_function_info")) return HandleGetFunctionInfo(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

UObject* FUnrealMCPMaterialHandler::LoadObjectAsset(const TSharedPtr<FJsonObject>& Params, FString& OutError) const
{
	const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
	if (Path.IsEmpty() || Path.Contains(TEXT("*")))
	{
		OutError = TEXT("Exact asset path is required");
		return nullptr;
	}
	return FUnrealMCPUtils::LoadAsset(Path, OutError);
}

UMaterialInterface* FUnrealMCPMaterialHandler::LoadMaterialInterface(
	const TSharedPtr<FJsonObject>& Params,
	FString& OutCode,
	FString& OutError) const
{
	UObject* Asset = LoadObjectAsset(Params, OutError);
	if (!Asset)
	{
		OutCode = TEXT("AssetNotFound");
		return nullptr;
	}
	if (UMaterialFunction* Function = Cast<UMaterialFunction>(Asset))
	{
		OutCode = TEXT("NotMaterialInterface");
		OutError = FString::Printf(TEXT("Asset '%s' is a Material Function"), *Function->GetPathName());
		return nullptr;
	}
	UMaterialInterface* Interface = Cast<UMaterialInterface>(Asset);
	if (!Interface || (!Interface->IsA(UMaterial::StaticClass()) && !Interface->IsA(UMaterialInstanceConstant::StaticClass())))
	{
		OutCode = TEXT("NotMaterial");
		OutError = FString::Printf(TEXT("Asset '%s' is not a Material or Material Instance Constant"), *Asset->GetPathName());
		return nullptr;
	}
	return Interface;
}

UMaterial* FUnrealMCPMaterialHandler::LoadMaterial(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError) const
{
	UObject* Asset = LoadObjectAsset(Params, OutError);
	if (!Asset)
	{
		OutCode = TEXT("AssetNotFound");
		return nullptr;
	}
	UMaterial* Material = Cast<UMaterial>(Asset);
	if (!Material)
	{
		OutCode = TEXT("NotMaterial");
		OutError = FString::Printf(TEXT("Asset '%s' is not a Material"), *Asset->GetPathName());
		return nullptr;
	}
	return Material;
}

UMaterialInstanceConstant* FUnrealMCPMaterialHandler::LoadInstance(
	const TSharedPtr<FJsonObject>& Params,
	FString& OutCode,
	FString& OutError) const
{
	UObject* Asset = LoadObjectAsset(Params, OutError);
	if (!Asset)
	{
		OutCode = TEXT("AssetNotFound");
		return nullptr;
	}
	UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Asset);
	if (!Instance)
	{
		OutCode = TEXT("NotMaterialInstance");
		OutError = FString::Printf(TEXT("Asset '%s' is not a Material Instance Constant"), *Asset->GetPathName());
		return nullptr;
	}
	return Instance;
}

bool FUnrealMCPMaterialHandler::LoadGraphOwner(
	const TSharedPtr<FJsonObject>& Params,
	UMaterial*& OutMaterial,
	UMaterialFunction*& OutFunction,
	UObject*& OutAsset,
	FString& OutCode,
	FString& OutError) const
{
	OutMaterial = nullptr;
	OutFunction = nullptr;
	OutAsset = LoadObjectAsset(Params, OutError);
	if (!OutAsset)
	{
		OutCode = TEXT("AssetNotFound");
		return false;
	}
	OutMaterial = Cast<UMaterial>(OutAsset);
	OutFunction = Cast<UMaterialFunction>(OutAsset);
	if (OutMaterial || OutFunction)
	{
		return true;
	}
	if (OutAsset->IsA(UMaterialInstanceConstant::StaticClass()))
	{
		OutCode = TEXT("GraphNotSupported");
		OutError = TEXT("Material Instance Constants do not have an expression graph");
		return false;
	}
	OutCode = TEXT("NotMaterial");
	OutError = FString::Printf(TEXT("Asset '%s' is not a Material or Material Function"), *OutAsset->GetPathName());
	return false;
}

namespace _MaterialHandler
{
	const TCHAR* FunctionInputTypeName(uint8 InputType)
	{
		switch (InputType)
		{
		case FunctionInput_Scalar: return TEXT("scalar");
		case FunctionInput_Vector2: return TEXT("vector2");
		case FunctionInput_Vector3: return TEXT("vector3");
		case FunctionInput_Vector4: return TEXT("vector4");
		case FunctionInput_Texture2D: return TEXT("texture2d");
		case FunctionInput_TextureCube: return TEXT("texturecube");
		case FunctionInput_Texture2DArray: return TEXT("texture2darray");
		case FunctionInput_VolumeTexture: return TEXT("volumetexture");
		case FunctionInput_StaticBool: return TEXT("static_bool");
		case FunctionInput_MaterialAttributes: return TEXT("material_attributes");
		case FunctionInput_TextureExternal: return TEXT("texture_external");
		default: return TEXT("unknown");
		}
	}

	const TCHAR* FunctionUsageName(EMaterialFunctionUsage Usage)
	{
		switch (Usage)
		{
		case EMaterialFunctionUsage::MaterialLayer: return TEXT("material_layer");
		case EMaterialFunctionUsage::MaterialLayerBlend: return TEXT("material_layer_blend");
		default: return TEXT("default");
		}
	}
}
#include "Handlers/Rendering/UnrealMCPMaterialHandlerTools.inl"
