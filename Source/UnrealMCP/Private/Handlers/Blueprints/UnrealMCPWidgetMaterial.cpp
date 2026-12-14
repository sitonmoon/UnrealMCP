#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Handlers/Blueprints/UnrealMCPWidgetAnimationShared.h"
#include "Components/RetainerBox.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Utils/UnrealMCPUtils.h"

namespace _WidgetHandler
{
	void AddScalarParameters(
		const UMaterialInterface* Material,
		TArray<TSharedPtr<FJsonValue>>& OutParameters)
	{
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Material->GetAllScalarParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos)
		{
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("name"), Info.Name.ToString());
			Json->SetStringField(TEXT("type"), TEXT("scalar"));
			Json->SetNumberField(TEXT("association"), static_cast<int32>(Info.Association));
			Json->SetNumberField(TEXT("index"), Info.Index);
			float Value = 0.0f;
			if (Material->GetScalarParameterValue(FHashedMaterialParameterInfo(Info.Name), Value))
			{
				Json->SetNumberField(TEXT("value"), Value);
			}
			OutParameters.Add(MakeShareable(new FJsonValueObject(Json)));
		}
	}

	void AddVectorParameters(
		const UMaterialInterface* Material,
		TArray<TSharedPtr<FJsonValue>>& OutParameters)
	{
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Material->GetAllVectorParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos)
		{
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("name"), Info.Name.ToString());
			Json->SetStringField(TEXT("type"), TEXT("vector"));
			Json->SetNumberField(TEXT("association"), static_cast<int32>(Info.Association));
			Json->SetNumberField(TEXT("index"), Info.Index);
			FLinearColor Value = FLinearColor::Black;
			if (Material->GetVectorParameterValue(FHashedMaterialParameterInfo(Info.Name), Value))
			{
				TSharedPtr<FJsonObject> Color = MakeShared<FJsonObject>();
				Color->SetNumberField(TEXT("r"), Value.R);
				Color->SetNumberField(TEXT("g"), Value.G);
				Color->SetNumberField(TEXT("b"), Value.B);
				Color->SetNumberField(TEXT("a"), Value.A);
				Json->SetObjectField(TEXT("value"), Color);
			}
			OutParameters.Add(MakeShareable(new FJsonValueObject(Json)));
		}
	}

	void AddTextureParameters(
		const UMaterialInterface* Material,
		TArray<TSharedPtr<FJsonValue>>& OutParameters)
	{
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		Material->GetAllTextureParameterInfo(Infos, Ids);
		for (const FMaterialParameterInfo& Info : Infos)
		{
			TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
			Json->SetStringField(TEXT("name"), Info.Name.ToString());
			Json->SetStringField(TEXT("type"), TEXT("texture"));
			Json->SetNumberField(TEXT("association"), static_cast<int32>(Info.Association));
			Json->SetNumberField(TEXT("index"), Info.Index);
			UTexture* Value = nullptr;
			if (Material->GetTextureParameterValue(FHashedMaterialParameterInfo(Info.Name), Value) && Value)
			{
				TSharedPtr<FJsonObject> Texture = MakeShared<FJsonObject>();
				Texture->SetStringField(TEXT("path"), Value->GetPathName());
				Texture->SetStringField(TEXT("class"), Value->GetClass()->GetPathName());
				Json->SetObjectField(TEXT("value"), Texture);
			}
			OutParameters.Add(MakeShareable(new FJsonValueObject(Json)));
		}
	}

	UMaterialInterface* GetRetainerEffectMaterial(URetainerBox* Retainer)
	{
		if (!Retainer)
		{
			return nullptr;
		}
		if (UMaterialInterface* EffectMaterial = Retainer->GetEffectMaterial())
		{
			return EffectMaterial;
		}
		const FObjectProperty* Property =
			FindFProperty<FObjectProperty>(URetainerBox::StaticClass(), TEXT("EffectMaterial"));
		return Property
			? Cast<UMaterialInterface>(Property->GetObjectPropertyValue_InContainer(Retainer))
			: nullptr;
	}
}

FUnrealMCPResult FUnrealMCPWidgetHandler::HandleListMaterialParameters(
	const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UWidgetBlueprint* WidgetBlueprint = LoadWidgetBlueprint(Params, Code, Error);
	if (!WidgetBlueprint)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const FString Source = FUnrealMCPUtils::GetStringParam(Params, TEXT("source"), TEXT("brush"));
	if (Source != TEXT("brush") && Source != TEXT("retainer_effect"))
	{
		TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
		Details->SetStringField(TEXT("parameter"), TEXT("source"));
		Details->SetStringField(TEXT("got"), Source);
		TArray<TSharedPtr<FJsonValue>> Allowed;
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("brush")));
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("retainer_effect")));
		Details->SetArrayField(TEXT("allowed"), Allowed);
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("source must be brush or retainer_effect"), Details);
	}
	const bool bIncludeTexture = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_texture"), true);
	const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("name"));
	const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForRead(WidgetBlueprint, WidgetName);
	if (!Lookup.Widget)
	{
		return FUnrealMCPResult::Error(Lookup.Code, Lookup.Message, Lookup.Details);
	}

	TArray<FName> Path;
	UMaterialInterface* Material = nullptr;
	FString Property = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
	FString SkippedReason;
	if (Source == TEXT("retainer_effect"))
	{
		URetainerBox* Retainer = Cast<URetainerBox>(Lookup.Widget);
		if (!Retainer)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("widget"), Lookup.Widget->GetName());
			Details->SetStringField(
				TEXT("widget_class"),
				Lookup.Widget->GetClass() ? Lookup.Widget->GetClass()->GetName() : FString());
			Details->SetStringField(TEXT("expected"), TEXT("RetainerBox"));
			return FUnrealMCPResult::Error(
				TEXT("NotSupportedForWidget"),
				TEXT("source=retainer_effect requires a RetainerBox widget"),
				Details);
		}
		Material = _WidgetHandler::GetRetainerEffectMaterial(Retainer);
		Property = TEXT("effect_material");
		if (!Material)
		{
			SkippedReason = TEXT("no_effect_material");
		}
	}
	else
	{
		const FUnrealMCPStatus Brush = _WidgetHandler::ResolveBrush(Lookup.Widget, Property, Path, Material);
		if (!Brush.bOk)
		{
			return FUnrealMCPResult::Error(Brush.Code, Brush.Message);
		}
		if (!Material)
		{
			SkippedReason = TEXT("no_material");
		}
	}

	TArray<TSharedPtr<FJsonValue>> Parameters;
	if (Material)
	{
		_WidgetHandler::AddScalarParameters(Material, Parameters);
		_WidgetHandler::AddVectorParameters(Material, Parameters);
		if (bIncludeTexture)
		{
			_WidgetHandler::AddTextureParameters(Material, Parameters);
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), WidgetBlueprint->GetPathName());
	Payload->SetStringField(TEXT("name"), Lookup.Widget->GetName());
	Payload->SetStringField(TEXT("source"), Source);
	Payload->SetStringField(TEXT("property"), Source == TEXT("retainer_effect")
		? Property
		: _WidgetHandler::BrushPathString(Path));
	Payload->SetStringField(TEXT("material"), Material ? Material->GetPathName() : FString());
	Payload->SetStringField(
		TEXT("material_class"),
		Material && Material->GetClass() ? Material->GetClass()->GetPathName() : FString());
	Payload->SetBoolField(TEXT("is_dynamic_material"), Cast<UMaterialInstanceDynamic>(Material) != nullptr);
	if (!SkippedReason.IsEmpty())
	{
		Payload->SetStringField(TEXT("skipped_reason"), SkippedReason);
	}
	Payload->SetArrayField(TEXT("parameters"), Parameters);
	Payload->SetNumberField(TEXT("parameters_total"), Parameters.Num());
	Payload->SetNumberField(TEXT("count"), Parameters.Num());
	FUnrealMCPUtils::ApplyArrayPaging(Payload, TEXT("parameters"), Params);
	return FUnrealMCPResult::Ok(Payload);
}
