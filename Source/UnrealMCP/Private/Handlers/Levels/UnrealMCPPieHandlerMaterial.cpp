#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

#include "Components/Image.h"
#include "Components/RetainerBox.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Utils/UnrealMCPUtils.h"

namespace _PieHandler
{
	struct FMaterialParameterSets
	{
		TArray<FMaterialParameterInfo> Scalars;
		TArray<FMaterialParameterInfo> Vectors;
		TArray<FMaterialParameterInfo> Textures;
	};

	FMaterialParameterSets CollectParameterSets(UMaterialInterface* Material)
	{
		FMaterialParameterSets Sets;
		if (!Material)
		{
			return Sets;
		}
		TArray<FGuid> Ids;
		Material->GetAllScalarParameterInfo(Sets.Scalars, Ids);
		Ids.Reset();
		Material->GetAllVectorParameterInfo(Sets.Vectors, Ids);
		Ids.Reset();
		Material->GetAllTextureParameterInfo(Sets.Textures, Ids);
		return Sets;
	}

	bool ContainsParameter(
		const TArray<FMaterialParameterInfo>& Infos,
		const FName& Name)
	{
		return Infos.ContainsByPredicate([&Name](const FMaterialParameterInfo& Info)
		{
			return Info.Name == Name;
		});
	}

	TArray<TSharedPtr<FJsonValue>> NameCandidates(
		const TArray<FMaterialParameterInfo>& Infos)
	{
		TArray<TSharedPtr<FJsonValue>> Values;
		for (const FMaterialParameterInfo& Info : Infos)
		{
			if (Values.Num() >= 5)
			{
				break;
			}
			Values.Add(MakeShared<FJsonValueString>(Info.Name.ToString()));
		}
		return Values;
	}

	bool ReadMaterialColor(const TSharedPtr<FJsonValue>& Value, FLinearColor& Out, FString& OutError)
	{
		if (!Value.IsValid())
		{
			OutError = TEXT("vector value is missing");
			return false;
		}
		if (Value->Type == EJson::Array)
		{
			const TArray<TSharedPtr<FJsonValue>>& Array = Value->AsArray();
			if (Array.Num() < 3 || Array.Num() > 4)
			{
				OutError = TEXT("vector arrays must have 3 or 4 numbers");
				return false;
			}
			const float R = static_cast<float>(Array[0]->AsNumber());
			const float G = static_cast<float>(Array[1]->AsNumber());
			const float B = static_cast<float>(Array[2]->AsNumber());
			const float A = Array.Num() > 3 ? static_cast<float>(Array[3]->AsNumber()) : 1.0f;
			if (!FMath::IsFinite(R) || !FMath::IsFinite(G)
				|| !FMath::IsFinite(B) || !FMath::IsFinite(A))
			{
				OutError = TEXT("vector components must be finite");
				return false;
			}
			Out = FLinearColor(R, G, B, A);
			return true;
		}
		if (Value->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> Object = Value->AsObject();
			double R = 0.0, G = 0.0, B = 0.0, A = 1.0;
			Object->TryGetNumberField(TEXT("r"), R);
			Object->TryGetNumberField(TEXT("g"), G);
			Object->TryGetNumberField(TEXT("b"), B);
			Object->TryGetNumberField(TEXT("a"), A);
			if (!FMath::IsFinite(R) || !FMath::IsFinite(G)
				|| !FMath::IsFinite(B) || !FMath::IsFinite(A))
			{
				OutError = TEXT("vector components must be finite");
				return false;
			}
			Out = FLinearColor(
				static_cast<float>(R), static_cast<float>(G),
				static_cast<float>(B), static_cast<float>(A));
			return true;
		}
		OutError = TEXT("vector must be {r,g,b,a} or [r,g,b,a]");
		return false;
	}

	UMaterialInstanceDynamic* ResolveImageMaterial(UImage* Image)
	{
		return Image ? Image->GetDynamicMaterial() : nullptr;
	}

	UMaterialInstanceDynamic* ResolveRetainerMaterial(URetainerBox* Retainer)
	{
		return Retainer ? Retainer->GetEffectMaterial() : nullptr;
	}

	void AppendParameters(
		UMaterialInterface* Material,
		int32 MaxParameters,
		TSharedPtr<FJsonObject>& OutBlock)
	{
		if (!Material || !OutBlock.IsValid())
		{
			return;
		}
		const FMaterialParameterSets Sets = CollectParameterSets(Material);
		TArray<TSharedPtr<FJsonValue>> Rows;
		const int32 Total = Sets.Scalars.Num() + Sets.Vectors.Num() + Sets.Textures.Num();
		for (const FMaterialParameterInfo& Info : Sets.Scalars)
		{
			if (Rows.Num() >= MaxParameters)
			{
				break;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Info.Name.ToString());
			Row->SetStringField(TEXT("type"), TEXT("scalar"));
			float Value = 0.0f;
			if (Material->GetScalarParameterValue(FHashedMaterialParameterInfo(Info.Name), Value))
			{
				Row->SetNumberField(TEXT("value"), Value);
			}
			Rows.Add(MakeShareable(new FJsonValueObject(Row)));
		}
		for (const FMaterialParameterInfo& Info : Sets.Vectors)
		{
			if (Rows.Num() >= MaxParameters)
			{
				break;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Info.Name.ToString());
			Row->SetStringField(TEXT("type"), TEXT("vector"));
			FLinearColor Value = FLinearColor::Black;
			if (Material->GetVectorParameterValue(FHashedMaterialParameterInfo(Info.Name), Value))
			{
				Row->SetObjectField(TEXT("value"), FUnrealMCPUtils::ColorToJson(Value));
			}
			Rows.Add(MakeShareable(new FJsonValueObject(Row)));
		}
		for (const FMaterialParameterInfo& Info : Sets.Textures)
		{
			if (Rows.Num() >= MaxParameters)
			{
				break;
			}
			TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Info.Name.ToString());
			Row->SetStringField(TEXT("type"), TEXT("texture"));
			UTexture* Value = nullptr;
			if (Material->GetTextureParameterValue(FHashedMaterialParameterInfo(Info.Name), Value) && Value)
			{
				TSharedPtr<FJsonObject> Texture = MakeShared<FJsonObject>();
				Texture->SetStringField(TEXT("path"), Value->GetPathName());
				Texture->SetStringField(TEXT("class"), Value->GetClass()->GetPathName());
				Row->SetObjectField(TEXT("value"), Texture);
			}
			Rows.Add(MakeShareable(new FJsonValueObject(Row)));
		}
		OutBlock->SetArrayField(TEXT("parameters"), Rows);
		OutBlock->SetNumberField(TEXT("parameters_total"), Total);
		OutBlock->SetNumberField(TEXT("parameters_count"), Rows.Num());
		OutBlock->SetBoolField(TEXT("parameters_truncated"), Rows.Num() < Total);
	}

	bool MaterialFail(
		const TCHAR* Code,
		const FString& Message,
		const TSharedPtr<FJsonObject>& Details,
		FString& OutCode,
		FString& OutMessage,
		TSharedPtr<FJsonObject>& OutDetails)
	{
		OutCode = Code;
		OutMessage = Message;
		OutDetails = Details;
		return false;
	}

	TSharedPtr<FJsonObject> RuntimeMaterialParametersToJson(UWidget* Target, int32 MaxParameters)
	{
		UMaterialInstanceDynamic* Material = nullptr;
		FString MaterialTarget;
		if (UImage* Image = Cast<UImage>(Target))
		{
			Material = ResolveImageMaterial(Image);
			MaterialTarget = TEXT("image");
		}
		else if (URetainerBox* Retainer = Cast<URetainerBox>(Target))
		{
			Material = ResolveRetainerMaterial(Retainer);
			MaterialTarget = TEXT("retainer_effect");
		}
		else
		{
			return nullptr;
		}
		TSharedPtr<FJsonObject> Block = MakeShared<FJsonObject>();
		Block->SetStringField(TEXT("target"), MaterialTarget);
		Block->SetStringField(TEXT("material"), Material ? Material->GetPathName() : FString());
		Block->SetStringField(
			TEXT("material_class"),
			Material && Material->GetClass() ? Material->GetClass()->GetPathName() : FString());
		Block->SetBoolField(TEXT("is_dynamic_material"), Material != nullptr);
		if (!Material)
		{
			Block->SetStringField(TEXT("skipped_reason"), TEXT("no_material"));
		}
		AppendParameters(Material, MaxParameters, Block);
		return Block;
	}

	bool ApplyRuntimeMaterialParameters(
		UWidget* Target,
		const TSharedPtr<FJsonObject>& Params,
		TSharedPtr<FJsonObject>& OutReadback,
		TArray<TSharedPtr<FJsonValue>>& OutApplied,
		FString& OutCode,
		FString& OutMessage,
		TSharedPtr<FJsonObject>& OutDetails)
	{
		OutReadback = MakeShared<FJsonObject>();
		if (!Target || !Params.IsValid())
		{
			return MaterialFail(TEXT("InvalidRequest"), TEXT("material parameters are missing"), nullptr, OutCode, OutMessage, OutDetails);
		}
		const FString RequestedTarget =
			FUnrealMCPUtils::GetStringParam(Params, TEXT("material_target"), TEXT("auto"));
		const FString MaterialTarget = RequestedTarget.ToLower();
		if (MaterialTarget != TEXT("auto") && MaterialTarget != TEXT("image")
			&& MaterialTarget != TEXT("retainer_effect"))
		{
			return MaterialFail(TEXT("InvalidRequest"), TEXT("material_target must be auto, image, or retainer_effect"), nullptr, OutCode, OutMessage, OutDetails);
		}
		UMaterialInstanceDynamic* Material = nullptr;
		FString ResolvedTarget = MaterialTarget;
		if (UImage* Image = Cast<UImage>(Target))
		{
			if (MaterialTarget == TEXT("retainer_effect"))
			{
				return MaterialFail(TEXT("NotSupportedForWidget"), TEXT("image widget does not have a retainer effect material"), nullptr, OutCode, OutMessage, OutDetails);
			}
			Material = ResolveImageMaterial(Image);
			ResolvedTarget = TEXT("image");
		}
		else if (URetainerBox* Retainer = Cast<URetainerBox>(Target))
		{
			if (MaterialTarget == TEXT("image"))
			{
				return MaterialFail(TEXT("NotSupportedForWidget"), TEXT("RetainerBox does not have an image material"), nullptr, OutCode, OutMessage, OutDetails);
			}
			Material = ResolveRetainerMaterial(Retainer);
			ResolvedTarget = TEXT("retainer_effect");
		}
		else
		{
			return MaterialFail(TEXT("NotSupportedForWidget"), TEXT("material parameters require an Image or RetainerBox widget"), nullptr, OutCode, OutMessage, OutDetails);
		}
		if (!Material)
		{
			return MaterialFail(TEXT("MaterialNotFound"), TEXT("widget has no dynamic material"), nullptr, OutCode, OutMessage, OutDetails);
		}

		const TSharedPtr<FJsonObject> Values = FUnrealMCPUtils::GetObjectParam(Params, TEXT("material_parameters"));
		if (!Values.IsValid())
		{
			return MaterialFail(TEXT("InvalidRequest"), TEXT("material_parameters must be an object"), nullptr, OutCode, OutMessage, OutDetails);
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Values->Values)
		{
			if (Pair.Key != TEXT("scalar") && Pair.Key != TEXT("vector") && Pair.Key != TEXT("texture"))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), Pair.Key);
				TArray<TSharedPtr<FJsonValue>> Allowed;
				Allowed.Add(MakeShared<FJsonValueString>(TEXT("scalar")));
				Allowed.Add(MakeShared<FJsonValueString>(TEXT("vector")));
				Allowed.Add(MakeShared<FJsonValueString>(TEXT("texture")));
				Details->SetArrayField(TEXT("allowed"), Allowed);
				return MaterialFail(TEXT("InvalidRequest"), TEXT("material_parameters may only contain scalar, vector, and texture"), Details, OutCode, OutMessage, OutDetails);
			}
			if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Object)
			{
				return MaterialFail(TEXT("InvalidRequest"), FString::Printf(TEXT("material_parameters.%s must be an object"), *Pair.Key), nullptr, OutCode, OutMessage, OutDetails);
			}
		}

		const FMaterialParameterSets Sets = CollectParameterSets(Material);
		TSharedPtr<FJsonObject> ScalarValues;
		TSharedPtr<FJsonObject> VectorValues;
		TSharedPtr<FJsonObject> TextureValues;
		struct FPendingTexture
		{
			FName Name;
			UTexture* Texture = nullptr;
		};
		TArray<FPendingTexture> PendingTextures;
		TMap<FName, float> PendingScalars;
		TMap<FName, FLinearColor> PendingVectors;

		if (const TSharedPtr<FJsonObject> Scalars = FUnrealMCPUtils::GetObjectParam(Values, TEXT("scalar")))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Scalars->Values)
			{
				const FName Name(*Pair.Key);
				if (!ContainsParameter(Sets.Scalars, Name))
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), Pair.Key);
					Details->SetStringField(TEXT("type"), TEXT("scalar"));
					Details->SetArrayField(TEXT("candidates"), NameCandidates(Sets.Scalars));
					return MaterialFail(TEXT("MaterialParameterNotFound"), FString::Printf(TEXT("scalar parameter '%s' was not found"), *Pair.Key), Details, OutCode, OutMessage, OutDetails);
				}
				double Number = 0.0;
				if (!Pair.Value.IsValid() || !Pair.Value->TryGetNumber(Number) || !FMath::IsFinite(Number))
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), Pair.Key);
					Details->SetStringField(TEXT("type"), TEXT("scalar"));
					Details->SetStringField(TEXT("expected"), TEXT("number"));
					return MaterialFail(TEXT("MaterialParameterTypeMismatch"), FString::Printf(TEXT("scalar parameter '%s' must be a number"), *Pair.Key), Details, OutCode, OutMessage, OutDetails);
				}
				PendingScalars.Add(Name, static_cast<float>(Number));
			}
		}
		if (const TSharedPtr<FJsonObject> Vectors = FUnrealMCPUtils::GetObjectParam(Values, TEXT("vector")))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Vectors->Values)
			{
				const FName Name(*Pair.Key);
				if (!ContainsParameter(Sets.Vectors, Name))
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), Pair.Key);
					Details->SetStringField(TEXT("type"), TEXT("vector"));
					Details->SetArrayField(TEXT("candidates"), NameCandidates(Sets.Vectors));
					return MaterialFail(TEXT("MaterialParameterNotFound"), FString::Printf(TEXT("vector parameter '%s' was not found"), *Pair.Key), Details, OutCode, OutMessage, OutDetails);
				}
				FLinearColor Color;
				FString ColorError;
				if (!ReadMaterialColor(Pair.Value, Color, ColorError))
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), Pair.Key);
					Details->SetStringField(TEXT("type"), TEXT("vector"));
					Details->SetStringField(TEXT("expected"), ColorError);
					return MaterialFail(TEXT("MaterialParameterTypeMismatch"), FString::Printf(TEXT("vector parameter '%s' is invalid"), *Pair.Key), Details, OutCode, OutMessage, OutDetails);
				}
				PendingVectors.Add(Name, Color);
			}
		}
		if (const TSharedPtr<FJsonObject> Textures = FUnrealMCPUtils::GetObjectParam(Values, TEXT("texture")))
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Textures->Values)
			{
				const FName Name(*Pair.Key);
				if (!ContainsParameter(Sets.Textures, Name))
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), Pair.Key);
					Details->SetStringField(TEXT("type"), TEXT("texture"));
					Details->SetArrayField(TEXT("candidates"), NameCandidates(Sets.Textures));
					return MaterialFail(TEXT("MaterialParameterNotFound"), FString::Printf(TEXT("texture parameter '%s' was not found"), *Pair.Key), Details, OutCode, OutMessage, OutDetails);
				}
				if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::String)
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), Pair.Key);
					Details->SetStringField(TEXT("type"), TEXT("texture"));
					Details->SetStringField(TEXT("expected"), TEXT("asset path"));
					return MaterialFail(TEXT("MaterialParameterTypeMismatch"), FString::Printf(TEXT("texture parameter '%s' must be an asset path"), *Pair.Key), Details, OutCode, OutMessage, OutDetails);
				}
				FString LoadError;
				UTexture* Texture = Cast<UTexture>(
					FUnrealMCPUtils::LoadAsset(Pair.Value->AsString(), LoadError));
				if (!Texture)
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetStringField(TEXT("parameter"), Pair.Key);
					Details->SetStringField(TEXT("asset"), Pair.Value->AsString());
					return MaterialFail(TEXT("TextureNotFound"), LoadError.IsEmpty() ? TEXT("texture was not found") : LoadError, Details, OutCode, OutMessage, OutDetails);
				}
				FPendingTexture Pending;
				Pending.Name = Name;
				Pending.Texture = Texture;
				PendingTextures.Add(Pending);
			}
		}

		for (const TPair<FName, float>& Pair : PendingScalars)
		{
			Material->SetScalarParameterValue(Pair.Key, Pair.Value);
			OutApplied.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("material_parameters.scalar.%s"), *Pair.Key.ToString())));
		}
		for (const TPair<FName, FLinearColor>& Pair : PendingVectors)
		{
			Material->SetVectorParameterValue(Pair.Key, Pair.Value);
			OutApplied.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("material_parameters.vector.%s"), *Pair.Key.ToString())));
		}
		for (const FPendingTexture& Pending : PendingTextures)
		{
			Material->SetTextureParameterValue(Pending.Name, Pending.Texture);
			OutApplied.Add(MakeShared<FJsonValueString>(FString::Printf(TEXT("material_parameters.texture.%s"), *Pending.Name.ToString())));
		}
		if (URetainerBox* Retainer = Cast<URetainerBox>(Target))
		{
			Retainer->RequestRender();
			OutReadback->SetBoolField(TEXT("render_requested"), true);
		}

		ScalarValues = MakeShared<FJsonObject>();
		for (const TPair<FName, float>& Pair : PendingScalars)
		{
			ScalarValues->SetNumberField(Pair.Key.ToString(), Pair.Value);
		}
		VectorValues = MakeShared<FJsonObject>();
		for (const TPair<FName, FLinearColor>& Pair : PendingVectors)
		{
			VectorValues->SetObjectField(Pair.Key.ToString(), FUnrealMCPUtils::ColorToJson(Pair.Value));
		}
		TextureValues = MakeShared<FJsonObject>();
		for (const FPendingTexture& Pending : PendingTextures)
		{
			TextureValues->SetStringField(Pending.Name.ToString(), Pending.Texture->GetPathName());
		}
		OutReadback->SetStringField(TEXT("target"), ResolvedTarget);
		OutReadback->SetStringField(TEXT("material"), Material->GetPathName());
		OutReadback->SetObjectField(TEXT("scalar"), ScalarValues);
		OutReadback->SetObjectField(TEXT("vector"), VectorValues);
		OutReadback->SetObjectField(TEXT("texture"), TextureValues);
		return true;
	}
}
