#include "Handlers/Assets/UnrealMCPCurveHandler.h"

#include "Curves/CurveFloat.h"
#include "Curves/CurveLinearColor.h"
#include "Curves/CurveVector.h"
#include "Utils/UnrealMCPUtils.h"

namespace _CurveHandler
{
	enum class Kind : uint8
	{
		Float,
		Vector,
		LinearColor,
	};

	struct ChannelRef
	{
		FString Name;
		FRichCurve* Curve = nullptr;
	};

	struct ChannelWrite
	{
		FString Name;
		TArray<FRichCurveKey> Keys;
		bool bSetPre = false;
		ERichCurveExtrapolation Pre = RCCE_Constant;
		bool bSetPost = false;
		ERichCurveExtrapolation Post = RCCE_Constant;
		bool bSetDefault = false;
		bool bClearDefault = false;
		float DefaultValue = 0.f;
	};

	struct Settings
	{
		bool bHasEvent = false;
		bool bEvent = false;
		bool bHue = false;
		float Hue = 0.f;
		bool bSaturation = false;
		float Saturation = 0.f;
		bool bBrightness = false;
		float Brightness = 0.f;
		bool bBrightnessCurve = false;
		float BrightnessCurve = 0.f;
		bool bVibrance = false;
		float Vibrance = 0.f;
		bool bMinAlpha = false;
		float MinAlpha = 0.f;
		bool bMaxAlpha = false;
		float MaxAlpha = 0.f;

		bool HasAny() const
		{
			return bHasEvent || bHue || bSaturation || bBrightness || bBrightnessCurve || bVibrance || bMinAlpha || bMaxAlpha;
		}

		bool HasColor() const
		{
			return bHue || bSaturation || bBrightness || bBrightnessCurve || bVibrance || bMinAlpha || bMaxAlpha;
		}
	};

	const TCHAR* KindName(Kind Kind)
	{
		switch (Kind)
		{
		case Kind::Float: return TEXT("float");
		case Kind::Vector: return TEXT("vector");
		case Kind::LinearColor: return TEXT("linear_color");
		default: return TEXT("float");
		}
	}

	bool TryKind(const UCurveBase* Curve, Kind& OutKind)
	{
		if (Curve && Curve->IsA(UCurveFloat::StaticClass()))
		{
			OutKind = Kind::Float;
			return true;
		}
		if (Curve && Curve->IsA(UCurveVector::StaticClass()))
		{
			OutKind = Kind::Vector;
			return true;
		}
		if (Curve && Curve->IsA(UCurveLinearColor::StaticClass()))
		{
			OutKind = Kind::LinearColor;
			return true;
		}
		return false;
	}

	void CollectChannels(UCurveBase* Curve, Kind Kind, TArray<ChannelRef>& OutChannels)
	{
		OutChannels.Reset();
		if (Kind == Kind::Float)
		{
			ChannelRef& Channel = OutChannels.AddDefaulted_GetRef();
			Channel.Name = TEXT("value");
			Channel.Curve = &CastChecked<UCurveFloat>(Curve)->FloatCurve;
			return;
		}
		if (Kind == Kind::Vector)
		{
			UCurveVector* VectorCurve = CastChecked<UCurveVector>(Curve);
			const TCHAR* Names[] = {TEXT("x"), TEXT("y"), TEXT("z")};
			for (int32 Index = 0; Index < 3; ++Index)
			{
				ChannelRef& Channel = OutChannels.AddDefaulted_GetRef();
				Channel.Name = Names[Index];
				Channel.Curve = &VectorCurve->FloatCurves[Index];
			}
			return;
		}

		UCurveLinearColor* ColorCurve = CastChecked<UCurveLinearColor>(Curve);
		const TCHAR* Names[] = {TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a")};
		for (int32 Index = 0; Index < 4; ++Index)
		{
			ChannelRef& Channel = OutChannels.AddDefaulted_GetRef();
			Channel.Name = Names[Index];
			Channel.Curve = &ColorCurve->FloatCurves[Index];
		}
	}

	bool ChannelAllowed(Kind Kind, const FString& Name)
	{
		if (Kind == Kind::Float)
		{
			return Name == TEXT("value");
		}
		if (Kind == Kind::Vector)
		{
			return Name == TEXT("x") || Name == TEXT("y") || Name == TEXT("z");
		}
		return Name == TEXT("r") || Name == TEXT("g") || Name == TEXT("b") || Name == TEXT("a");
	}

	TSharedPtr<FJsonObject> ChannelToJson(
		const ChannelRef& Channel,
		int32 Offset = 0,
		int32 Limit = 0,
		bool bIncludePaging = false)
	{
		TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("pre"), FUnrealMCPUtils::RichCurveExtrapolationToString(Channel.Curve->PreInfinityExtrap));
		Object->SetStringField(TEXT("post"), FUnrealMCPUtils::RichCurveExtrapolationToString(Channel.Curve->PostInfinityExtrap));
		if (Channel.Curve->DefaultValue == MAX_flt)
		{
			Object->SetField(TEXT("default"), MakeShared<FJsonValueNull>());
		}
		else
		{
			Object->SetNumberField(TEXT("default"), Channel.Curve->DefaultValue);
		}

		const TArray<FRichCurveKey>& CurveKeys = Channel.Curve->GetConstRefOfKeys();
		const int32 Total = CurveKeys.Num();
		const int32 Start = FMath::Clamp(Offset, 0, Total);
		const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
		TArray<TSharedPtr<FJsonValue>> Keys;
		Keys.Reserve(FMath::Max(0, End - Start));
		for (int32 Index = Start; Index < End; ++Index)
		{
			Keys.Add(MakeShared<FJsonValueObject>(FUnrealMCPUtils::RichCurveKeyToJson(CurveKeys[Index])));
		}
		Object->SetArrayField(TEXT("keys"), Keys);
		if (bIncludePaging)
		{
			Object->SetNumberField(TEXT("total"), Total);
			Object->SetNumberField(TEXT("offset"), Start);
			Object->SetNumberField(TEXT("limit"), Limit);
			Object->SetNumberField(TEXT("count"), Keys.Num());
			Object->SetBoolField(TEXT("truncated"), Start + Keys.Num() < Total);
		}
		return Object;
	}

	TSharedPtr<FJsonObject> KeysToJson(
		UCurveBase* Curve,
		Kind Kind,
		int32 Offset = 0,
		int32 Limit = 0,
		bool bIncludePaging = false)
	{
		TArray<ChannelRef> Channels;
		CollectChannels(Curve, Kind, Channels);

		TSharedPtr<FJsonObject> ChannelObject = MakeShared<FJsonObject>();
		int32 KeysTotal = 0;
		int32 KeysReturned = 0;
		bool bTruncated = false;
		for (const ChannelRef& Channel : Channels)
		{
			ChannelObject->SetObjectField(Channel.Name, ChannelToJson(Channel, Offset, Limit, bIncludePaging));
			if (bIncludePaging && Channel.Curve)
			{
				const int32 ChannelTotal = Channel.Curve->GetNumKeys();
				const int32 Start = FMath::Clamp(Offset, 0, ChannelTotal);
				const int32 End = Limit > 0 ? FMath::Min(ChannelTotal, Start + Limit) : ChannelTotal;
				KeysTotal += ChannelTotal;
				KeysReturned += End - Start;
				bTruncated = bTruncated || End < ChannelTotal;
			}
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Curve->GetPathName());
		Payload->SetStringField(TEXT("type"), KindName(Kind));
		Payload->SetObjectField(TEXT("channels"), ChannelObject);
		if (bIncludePaging)
		{
			Payload->SetNumberField(TEXT("offset"), Offset);
			Payload->SetNumberField(TEXT("limit"), Limit);
			Payload->SetNumberField(TEXT("channels_total"), Channels.Num());
			Payload->SetNumberField(TEXT("keys_total"), KeysTotal);
			Payload->SetNumberField(TEXT("keys_count"), KeysReturned);
			Payload->SetBoolField(TEXT("truncated"), bTruncated);
		}
		return Payload;
	}

	TSharedPtr<FJsonObject> InfoToJson(UCurveBase* Curve, Kind Kind)
	{
		TArray<ChannelRef> Channels;
		CollectChannels(Curve, Kind, Channels);

		TArray<TSharedPtr<FJsonValue>> ChannelValues;
		ChannelValues.Reserve(Channels.Num());
		for (const ChannelRef& Channel : Channels)
		{
			TSharedPtr<FJsonObject> Item = MakeShared<FJsonObject>();
			Item->SetStringField(TEXT("name"), Channel.Name);
			Item->SetNumberField(TEXT("key_count"), Channel.Curve->GetNumKeys());
			ChannelValues.Add(MakeShared<FJsonValueObject>(Item));
		}

		float TimeMin = 0.f;
		float TimeMax = 0.f;
		float ValueMin = 0.f;
		float ValueMax = 0.f;
		Curve->GetTimeRange(TimeMin, TimeMax);
		Curve->GetValueRange(ValueMin, ValueMax);

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Curve->GetPathName());
		Payload->SetStringField(TEXT("type"), KindName(Kind));
		Payload->SetArrayField(TEXT("channels"), ChannelValues);
		Payload->SetNumberField(TEXT("time_min"), TimeMin);
		Payload->SetNumberField(TEXT("time_max"), TimeMax);
		Payload->SetNumberField(TEXT("value_min"), ValueMin);
		Payload->SetNumberField(TEXT("value_max"), ValueMax);
		if (Kind == Kind::Float)
		{
			Payload->SetBoolField(TEXT("is_event"), CastChecked<UCurveFloat>(Curve)->bIsEventCurve);
		}
		else if (Kind == Kind::LinearColor)
		{
			const UCurveLinearColor* ColorCurve = CastChecked<UCurveLinearColor>(Curve);
			Payload->SetNumberField(TEXT("adjust_hue"), ColorCurve->AdjustHue);
			Payload->SetNumberField(TEXT("adjust_saturation"), ColorCurve->AdjustSaturation);
			Payload->SetNumberField(TEXT("adjust_brightness"), ColorCurve->AdjustBrightness);
			Payload->SetNumberField(TEXT("adjust_brightness_curve"), ColorCurve->AdjustBrightnessCurve);
			Payload->SetNumberField(TEXT("adjust_vibrance"), ColorCurve->AdjustVibrance);
			Payload->SetNumberField(TEXT("adjust_min_alpha"), ColorCurve->AdjustMinAlpha);
			Payload->SetNumberField(TEXT("adjust_max_alpha"), ColorCurve->AdjustMaxAlpha);
		}
		return Payload;
	}

	UCurveBase* Load(const TSharedPtr<FJsonObject>& Params, Kind& OutKind, FString& OutCode, FString& OutError)
	{
		const FString Path = FUnrealMCPUtils::GetStringParam(Params, TEXT("path"));
		if (Path.IsEmpty() || Path.Contains(TEXT("*")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("Exact asset path is required");
			return nullptr;
		}

		UObject* Object = FUnrealMCPUtils::LoadAsset(Path, OutError);
		if (!Object)
		{
			OutCode = TEXT("AssetNotFound");
			return nullptr;
		}

		UCurveBase* Curve = Cast<UCurveBase>(Object);
		if (!Curve || !TryKind(Curve, OutKind))
		{
			OutCode = TEXT("NotCurve");
			OutError = FString::Printf(TEXT("Asset '%s' is not a CurveFloat, CurveVector, or CurveLinearColor"), *Path);
			return nullptr;
		}
		return Curve;
	}

	bool ParseKey(const TSharedPtr<FJsonObject>& Object, const FString& ChannelName, int32 Index, FRichCurveKey& OutKey, FString& OutError)
	{
		if (!Object.IsValid())
		{
			OutError = FString::Printf(TEXT("Channel '%s' key %d must be an object"), *ChannelName, Index);
			return false;
		}
		if (!FUnrealMCPUtils::ParseRichCurveKey(Object, OutKey, OutError))
		{
			OutError = FString::Printf(TEXT("Channel '%s' key %d: %s"), *ChannelName, Index, *OutError);
			return false;
		}
		return true;
	}

	bool ParseChannel(
		const FString& Name,
		const TSharedPtr<FJsonValue>& Value,
		ChannelWrite& OutWrite,
		FString& OutCode,
		FString& OutError)
	{
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Value.IsValid() || !Value->TryGetObject(Object) || Object == nullptr || !Object->IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Channel '%s' must be an object"), *Name);
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
		if (!(*Object)->TryGetArrayField(TEXT("keys"), Keys) || Keys == nullptr)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Channel '%s' requires a keys array"), *Name);
			return false;
		}

		OutWrite.Name = Name;
		OutWrite.Keys.Reserve(Keys->Num());
		for (int32 Index = 0; Index < Keys->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* KeyObject = nullptr;
			if (!(*Keys)[Index].IsValid() || !(*Keys)[Index]->TryGetObject(KeyObject) || KeyObject == nullptr)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Channel '%s' key %d must be an object"), *Name, Index);
				return false;
			}
			FRichCurveKey Key;
			if (!ParseKey(*KeyObject, Name, Index, Key, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			OutWrite.Keys.Add(Key);
		}

		OutWrite.Keys.Sort([](const FRichCurveKey& A, const FRichCurveKey& B)
		{
			return A.Time < B.Time;
		});
		for (int32 Index = 1; Index < OutWrite.Keys.Num(); ++Index)
		{
			if (FMath::IsNearlyEqual(OutWrite.Keys[Index].Time, OutWrite.Keys[Index - 1].Time, KINDA_SMALL_NUMBER))
			{
				OutCode = TEXT("DuplicateTime");
				OutError = FString::Printf(
					TEXT("Duplicate time %g on channel '%s'"),
					OutWrite.Keys[Index].Time,
					*Name);
				return false;
			}
		}

		if ((*Object)->HasField(TEXT("pre")) || (*Object)->HasField(TEXT("post")))
		{
			ERichCurveExtrapolation Pre = RCCE_Constant;
			ERichCurveExtrapolation Post = RCCE_Constant;
			if (!FUnrealMCPUtils::ReadRichCurveExtrapolationField(*Object, TEXT("pre"), RCCE_Constant, Pre, OutError)
				|| !FUnrealMCPUtils::ReadRichCurveExtrapolationField(*Object, TEXT("post"), RCCE_Constant, Post, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Channel '%s': %s"), *Name, *OutError);
				return false;
			}
			OutWrite.bSetPre = (*Object)->HasField(TEXT("pre"));
			OutWrite.bSetPost = (*Object)->HasField(TEXT("post"));
			OutWrite.Pre = Pre;
			OutWrite.Post = Post;
		}

		if ((*Object)->HasField(TEXT("default")))
		{
			OutWrite.bSetDefault = true;
			const TSharedPtr<FJsonValue> Field = (*Object)->TryGetField(TEXT("default"));
			if (!Field.IsValid() || Field->Type == EJson::Null)
			{
				OutWrite.bClearDefault = true;
			}
			else if (Field->Type == EJson::Number)
			{
				const double Number = Field->AsNumber();
				if (!FMath::IsFinite(Number))
				{
					OutCode = TEXT("InvalidRequest");
					OutError = FString::Printf(TEXT("Channel '%s' default must be finite"), *Name);
					return false;
				}
				OutWrite.DefaultValue = static_cast<float>(Number);
			}
			else
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Channel '%s' default must be a number or null"), *Name);
				return false;
			}
		}
		return true;
	}

	bool ParseChannels(
		const TSharedPtr<FJsonObject>& Params,
		Kind Kind,
		bool bRequired,
		TArray<ChannelWrite>& OutWrites,
		FString& OutCode,
		FString& OutError)
	{
		OutWrites.Reset();
		if (!Params.IsValid() || !Params->HasField(TEXT("channels")))
		{
			if (bRequired)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("channels is required");
				return false;
			}
			return true;
		}

		const TSharedPtr<FJsonObject> Channels = FUnrealMCPUtils::GetObjectParam(Params, TEXT("channels"));
		if (!Channels.IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("channels must be an object");
			return false;
		}
		if (Channels->Values.Num() == 0)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("At least one channel is required");
			return false;
		}

		TSet<FString> Seen;
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Channels->Values)
		{
			const FString Name = Pair.Key.ToLower();
			if (Seen.Contains(Name))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Duplicate channel '%s'"), *Name);
				return false;
			}
			Seen.Add(Name);
			if (!ChannelAllowed(Kind, Name))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Unknown channel '%s' for a %s curve"), *Pair.Key, KindName(Kind));
				return false;
			}

			ChannelWrite Write;
			if (!ParseChannel(Name, Pair.Value, Write, OutCode, OutError))
			{
				return false;
			}
			OutWrites.Add(MoveTemp(Write));
		}
		return true;
	}

	FRichCurve* FindChannel(UCurveBase* Curve, Kind Kind, const FString& Name)
	{
		TArray<ChannelRef> Channels;
		CollectChannels(Curve, Kind, Channels);
		for (const ChannelRef& Channel : Channels)
		{
			if (Channel.Name == Name)
			{
				return Channel.Curve;
			}
		}
		return nullptr;
	}

	void ApplyWrite(FRichCurve& Curve, const ChannelWrite& Write)
	{
		Curve.SetKeys(Write.Keys);
		if (Write.bSetPre)
		{
			Curve.PreInfinityExtrap = Write.Pre;
		}
		if (Write.bSetPost)
		{
			Curve.PostInfinityExtrap = Write.Post;
		}
		if (Write.bSetDefault)
		{
			if (Write.bClearDefault)
			{
				Curve.ClearDefaultValue();
			}
			else
			{
				Curve.SetDefaultValue(Write.DefaultValue);
			}
		}
	}

	bool WriteMatches(const FRichCurve& Curve, const ChannelWrite& Write)
	{
		FRichCurve Proposed = Curve;
		ApplyWrite(Proposed, Write);
		return Proposed == Curve && FUnrealMCPUtils::DefaultsEqual(Proposed.DefaultValue, Curve.DefaultValue);
	}

	void ApplyWrites(UCurveBase* Curve, Kind Kind, const TArray<ChannelWrite>& Writes)
	{
		TArray<FRichCurveEditInfo> Changed;
		Changed.Reserve(Writes.Num());
		for (const ChannelWrite& Write : Writes)
		{
			FRichCurve* Channel = FindChannel(Curve, Kind, Write.Name);
			if (!Channel)
			{
				continue;
			}
			ApplyWrite(*Channel, Write);
			Changed.Add(FRichCurveEditInfo(Channel, FName(*Write.Name)));
		}
		Curve->OnCurveChanged(Changed);
	}

	bool ReadUnitFloat(
		const TSharedPtr<FJsonObject>& Params,
		const TCHAR* Key,
		bool& bPresent,
		float& OutValue,
		FString& OutError)
	{
		double Number = 0.0;
		if (!FUnrealMCPUtils::ReadNumber(Params, Key, false, bPresent, Number, OutError))
		{
			return false;
		}
		if (bPresent && (Number < 0.0 || Number > 1.0))
		{
			OutError = FString::Printf(TEXT("%s must be from 0 to 1"), Key);
			return false;
		}
		OutValue = static_cast<float>(Number);
		return true;
	}

	bool ParseSettings(const TSharedPtr<FJsonObject>& Params, Settings& OutSettings, FString& OutError)
	{
		if (!FUnrealMCPUtils::TryReadPresentBool(Params, TEXT("is_event"), OutSettings.bHasEvent, OutSettings.bEvent, OutError))
		{
			return false;
		}
		bool bPresent = false;
		double Hue = 0.0;
		if (!FUnrealMCPUtils::ReadNumber(Params, TEXT("adjust_hue"), false, bPresent, Hue, OutError))
		{
			return false;
		}
		if (bPresent && (Hue < 0.0 || Hue > 359.0))
		{
			OutError = TEXT("adjust_hue must be from 0 to 359");
			return false;
		}
		OutSettings.bHue = bPresent;
		OutSettings.Hue = static_cast<float>(Hue);

		return ReadUnitFloat(Params, TEXT("adjust_saturation"), OutSettings.bSaturation, OutSettings.Saturation, OutError)
			&& ReadUnitFloat(Params, TEXT("adjust_brightness"), OutSettings.bBrightness, OutSettings.Brightness, OutError)
			&& ReadUnitFloat(Params, TEXT("adjust_brightness_curve"), OutSettings.bBrightnessCurve, OutSettings.BrightnessCurve, OutError)
			&& ReadUnitFloat(Params, TEXT("adjust_vibrance"), OutSettings.bVibrance, OutSettings.Vibrance, OutError)
			&& ReadUnitFloat(Params, TEXT("adjust_min_alpha"), OutSettings.bMinAlpha, OutSettings.MinAlpha, OutError)
			&& ReadUnitFloat(Params, TEXT("adjust_max_alpha"), OutSettings.bMaxAlpha, OutSettings.MaxAlpha, OutError);
	}

	bool SettingsMatch(const UCurveBase* Curve, Kind Kind, const Settings& Settings)
	{
		if (Kind == Kind::Float)
		{
			const UCurveFloat* FloatCurve = CastChecked<UCurveFloat>(Curve);
			return !Settings.bHasEvent || FloatCurve->bIsEventCurve == Settings.bEvent;
		}

		const UCurveLinearColor* ColorCurve = CastChecked<UCurveLinearColor>(Curve);
		if (Settings.bHue && !FMath::IsNearlyEqual(ColorCurve->AdjustHue, Settings.Hue))
		{
			return false;
		}
		if (Settings.bSaturation && !FMath::IsNearlyEqual(ColorCurve->AdjustSaturation, Settings.Saturation))
		{
			return false;
		}
		if (Settings.bBrightness && !FMath::IsNearlyEqual(ColorCurve->AdjustBrightness, Settings.Brightness))
		{
			return false;
		}
		if (Settings.bBrightnessCurve && !FMath::IsNearlyEqual(ColorCurve->AdjustBrightnessCurve, Settings.BrightnessCurve))
		{
			return false;
		}
		if (Settings.bVibrance && !FMath::IsNearlyEqual(ColorCurve->AdjustVibrance, Settings.Vibrance))
		{
			return false;
		}
		if (Settings.bMinAlpha && !FMath::IsNearlyEqual(ColorCurve->AdjustMinAlpha, Settings.MinAlpha))
		{
			return false;
		}
		if (Settings.bMaxAlpha && !FMath::IsNearlyEqual(ColorCurve->AdjustMaxAlpha, Settings.MaxAlpha))
		{
			return false;
		}
		return true;
	}

	void ApplySettings(UCurveBase* Curve, Kind Kind, const Settings& Settings)
	{
		if (Kind == Kind::Float)
		{
			if (Settings.bHasEvent)
			{
				CastChecked<UCurveFloat>(Curve)->bIsEventCurve = Settings.bEvent;
			}
			return;
		}

		UCurveLinearColor* ColorCurve = CastChecked<UCurveLinearColor>(Curve);
		if (Settings.bHue)
		{
			ColorCurve->AdjustHue = Settings.Hue;
		}
		if (Settings.bSaturation)
		{
			ColorCurve->AdjustSaturation = Settings.Saturation;
		}
		if (Settings.bBrightness)
		{
			ColorCurve->AdjustBrightness = Settings.Brightness;
		}
		if (Settings.bBrightnessCurve)
		{
			ColorCurve->AdjustBrightnessCurve = Settings.BrightnessCurve;
		}
		if (Settings.bVibrance)
		{
			ColorCurve->AdjustVibrance = Settings.Vibrance;
		}
		if (Settings.bMinAlpha)
		{
			ColorCurve->AdjustMinAlpha = Settings.MinAlpha;
		}
		if (Settings.bMaxAlpha)
		{
			ColorCurve->AdjustMaxAlpha = Settings.MaxAlpha;
		}
	}
}

FUnrealMCPResult FUnrealMCPCurveHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("get_keys")) return HandleGetKeys(Params);
	if (Method == TEXT("set_keys")) return HandleSetKeys(Params);
	if (Method == TEXT("eval")) return HandleEval(Params);
	if (Method == TEXT("set_settings")) return HandleSetSettings(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPCurveHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const FString Type = FUnrealMCPUtils::GetStringParam(Params, TEXT("type")).ToLower();
	UClass* Class = nullptr;
	_CurveHandler::Kind Kind = _CurveHandler::Kind::Float;
	if (Type == TEXT("float"))
	{
		Class = UCurveFloat::StaticClass();
		Kind = _CurveHandler::Kind::Float;
	}
	else if (Type == TEXT("vector"))
	{
		Class = UCurveVector::StaticClass();
		Kind = _CurveHandler::Kind::Vector;
	}
	else if (Type == TEXT("linear_color"))
	{
		Class = UCurveLinearColor::StaticClass();
		Kind = _CurveHandler::Kind::LinearColor;
	}
	else
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("type must be float, vector, or linear_color"));
	}

	FString Code;
	FString Error;
	TArray<_CurveHandler::ChannelWrite> Writes;
	if (!_CurveHandler::ParseChannels(Params, Kind, false, Writes, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FUnrealMCPAssetPath Parsed;
	UPackage* Package = FUnrealMCPUtils::CreateAssetPackage(FUnrealMCPUtils::GetStringParam(Params, TEXT("path")), Parsed, Code, Error);
	if (!Package)
	{
		if (Code == TEXT("AlreadyExists"))
		{
			Code = TEXT("AssetExists");
		}
		return FUnrealMCPResult::Error(Code, Error);
	}

	UCurveBase* Curve = NewObject<UCurveBase>(Package, Class, *Parsed.AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Curve)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create curve asset"));
	}

	if (Writes.Num() > 0)
	{
		_CurveHandler::ApplyWrites(Curve, Kind, Writes);
	}

	FUnrealMCPUtils::RegisterCreatedAsset(Curve);
	return FUnrealMCPUtils::FinishAssetWrite(Curve, Params, _CurveHandler::InfoToJson(Curve, Kind), true);
}

FUnrealMCPResult FUnrealMCPCurveHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	_CurveHandler::Kind Kind = _CurveHandler::Kind::Float;
	UCurveBase* Curve = _CurveHandler::Load(Params, Kind, Code, Error);
	if (!Curve)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_CurveHandler::InfoToJson(Curve, Kind));
}

FUnrealMCPResult FUnrealMCPCurveHandler::HandleGetKeys(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	_CurveHandler::Kind Kind = _CurveHandler::Kind::Float;
	UCurveBase* Curve = _CurveHandler::Load(Params, Kind, Code, Error);
	if (!Curve)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	return FUnrealMCPResult::Ok(_CurveHandler::KeysToJson(Curve, Kind, Offset, Limit, true));
}

FUnrealMCPResult FUnrealMCPCurveHandler::HandleSetKeys(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	_CurveHandler::Kind Kind = _CurveHandler::Kind::Float;
	UCurveBase* Curve = _CurveHandler::Load(Params, Kind, Code, Error);
	if (!Curve)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<_CurveHandler::ChannelWrite> Writes;
	if (!_CurveHandler::ParseChannels(Params, Kind, true, Writes, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bChanged = false;
	for (const _CurveHandler::ChannelWrite& Write : Writes)
	{
		const FRichCurve* Channel = _CurveHandler::FindChannel(Curve, Kind, Write.Name);
		if (!Channel || !_CurveHandler::WriteMatches(*Channel, Write))
		{
			bChanged = true;
			break;
		}
	}
	if (!bChanged)
	{
		TSharedPtr<FJsonObject> Payload = _CurveHandler::KeysToJson(Curve, Kind);
		Payload->SetBoolField(TEXT("save_requested"), FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true));
		Payload->SetBoolField(TEXT("saved"), false);
		Payload->SetBoolField(TEXT("dirty"), Curve->GetOutermost() && Curve->GetOutermost()->IsDirty());
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Curve, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	_CurveHandler::ApplyWrites(Curve, Kind, Writes);
	return FUnrealMCPUtils::FinishAssetWrite(Curve, Params, _CurveHandler::KeysToJson(Curve, Kind));
}

FUnrealMCPResult FUnrealMCPCurveHandler::HandleEval(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	_CurveHandler::Kind Kind = _CurveHandler::Kind::Float;
	UCurveBase* Curve = _CurveHandler::Load(Params, Kind, Code, Error);
	if (!Curve)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bPresent = false;
	double Time = 0.0;
	if (!FUnrealMCPUtils::ReadNumber(Params, TEXT("time"), true, bPresent, Time, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Curve->GetPathName());
	Payload->SetStringField(TEXT("type"), _CurveHandler::KindName(Kind));
	Payload->SetNumberField(TEXT("time"), Time);
	const float SampleTime = static_cast<float>(Time);
	if (Kind == _CurveHandler::Kind::Float)
	{
		Payload->SetNumberField(TEXT("value"), CastChecked<UCurveFloat>(Curve)->GetFloatValue(SampleTime));
	}
	else if (Kind == _CurveHandler::Kind::Vector)
	{
		const FVector Value = CastChecked<UCurveVector>(Curve)->GetVectorValue(SampleTime);
		Payload->SetNumberField(TEXT("x"), Value.X);
		Payload->SetNumberField(TEXT("y"), Value.Y);
		Payload->SetNumberField(TEXT("z"), Value.Z);
	}
	else
	{
		const FLinearColor Value = CastChecked<UCurveLinearColor>(Curve)->GetLinearColorValue(SampleTime);
		Payload->SetNumberField(TEXT("r"), Value.R);
		Payload->SetNumberField(TEXT("g"), Value.G);
		Payload->SetNumberField(TEXT("b"), Value.B);
		Payload->SetNumberField(TEXT("a"), Value.A);
	}
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPCurveHandler::HandleSetSettings(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	_CurveHandler::Kind Kind = _CurveHandler::Kind::Float;
	UCurveBase* Curve = _CurveHandler::Load(Params, Kind, Code, Error);
	if (!Curve)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	_CurveHandler::Settings SettingsValue;
	if (!_CurveHandler::ParseSettings(Params, SettingsValue, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (!SettingsValue.HasAny())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("At least one setting is required"));
	}
	if (Kind == _CurveHandler::Kind::Vector || (Kind == _CurveHandler::Kind::Float && SettingsValue.HasColor()) || (Kind == _CurveHandler::Kind::LinearColor && SettingsValue.bHasEvent))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("Setting does not apply to this curve type"));
	}

	if (_CurveHandler::SettingsMatch(Curve, Kind, SettingsValue))
	{
		return FUnrealMCPResult::Ok(_CurveHandler::InfoToJson(Curve, Kind));
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Curve, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	_CurveHandler::ApplySettings(Curve, Kind, SettingsValue);
	Curve->PostEditChange();
	return FUnrealMCPUtils::FinishAssetWrite(Curve, Params, _CurveHandler::InfoToJson(Curve, Kind));
}
