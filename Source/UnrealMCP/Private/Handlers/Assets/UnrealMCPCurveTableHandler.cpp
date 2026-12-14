#include "Handlers/Assets/UnrealMCPCurveTableHandler.h"

#include "CurveTableEditorUtils.h"
#include "Curves/SimpleCurve.h"
#include "Engine/CompositeCurveTable.h"
#include "Engine/CurveTable.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"

namespace _CurveTableHandler
{
	const int32 MaxBatchRows = 1000;

	TArray<FString> RowCandidates(const UCurveTable* Table)
	{
		TArray<FString> Names;
		if (Table)
		{
			for (const TPair<FName, FRealCurve*>& Pair : Table->GetRowMap())
			{
				Names.Add(Pair.Key.ToString());
			}
		}
		return Names;
	}

	const TCHAR* RichKeyFields[] = {
		TEXT("interp"),
		TEXT("tangent_mode"),
		TEXT("arrive_tangent"),
		TEXT("leave_tangent"),
		TEXT("tangent_weight"),
		TEXT("arrive_weight"),
		TEXT("leave_weight"),
	};

	struct RowWrite
	{
		FName Name;
		FString NameText;
		bool bRich = false;
		TArray<FRichCurveKey> RichKeys;
		TArray<FSimpleCurveKey> SimpleKeys;
		bool bSetInterp = false;
		ERichCurveInterpMode Interp = RCIM_Linear;
		bool bSetPre = false;
		ERichCurveExtrapolation Pre = RCCE_Constant;
		bool bSetPost = false;
		ERichCurveExtrapolation Post = RCCE_Constant;
		bool bSetDefault = false;
		bool bClearDefault = false;
		float DefaultValue = 0.f;
	};

	struct KeptRow
	{
		FName Name;
		TUniquePtr<FRealCurve> Curve;
	};

	const TCHAR* ModeName(ECurveTableMode Mode)
	{
		switch (Mode)
		{
		case ECurveTableMode::SimpleCurves: return TEXT("simple");
		case ECurveTableMode::RichCurves: return TEXT("rich");
		default: return TEXT("empty");
		}
	}

	bool ParseMode(const FString& Text, ECurveTableMode& OutMode, FString& OutError)
	{
		if (Text.Equals(TEXT("simple"), ESearchCase::IgnoreCase))
		{
			OutMode = ECurveTableMode::SimpleCurves;
			return true;
		}
		if (Text.Equals(TEXT("rich"), ESearchCase::IgnoreCase))
		{
			OutMode = ECurveTableMode::RichCurves;
			return true;
		}
		OutError = TEXT("mode must be simple or rich");
		return false;
	}

	bool MakeRowName(const FString& Text, FName& OutName, FString& OutError)
	{
		if (Text.IsEmpty())
		{
			OutError = TEXT("Row name is required");
			return false;
		}

		const TCHAR* Invalid = INVALID_NAME_CHARACTERS;
		for (const TCHAR Char : Text)
		{
			if (FCString::Strchr(Invalid, Char) != nullptr)
			{
				OutError = FString::Printf(TEXT("Row name '%s' contains an invalid character"), *Text);
				return false;
			}
		}

		OutName = FName(*Text);
		if (OutName.IsNone())
		{
			OutError = FString::Printf(TEXT("Row name '%s' is invalid"), *Text);
			return false;
		}
		return true;
	}

	UCurveTable* Load(const TSharedPtr<FJsonObject>& Params, FString& OutCode, FString& OutError)
	{
		return FUnrealMCPUtils::LoadExactAsset<UCurveTable>(Params, TEXT("NotCurveTable"), OutCode, OutError);
	}

	FUnrealMCPResult RejectComposite(const UCurveTable* Table)
	{
		if (Table && Table->IsA<UCompositeCurveTable>())
		{
			return FUnrealMCPResult::Error(
				TEXT("CompositeCurveTable"),
				TEXT("Composite Curve Table rows cannot be edited"));
		}
		return FUnrealMCPResult::Ok();
	}

	TArray<FString> ParentPaths(const UCompositeCurveTable* Composite)
	{
		TArray<FString> Paths;
		if (!Composite)
		{
			return Paths;
		}

		FArrayProperty* Property = FindFProperty<FArrayProperty>(UCompositeCurveTable::StaticClass(), TEXT("ParentTables"));
		FObjectProperty* Inner = Property ? CastField<FObjectProperty>(Property->Inner) : nullptr;
		if (!Property || !Inner)
		{
			return Paths;
		}

		FScriptArrayHelper Helper(Property, Property->ContainerPtrToValuePtr<void>(Composite));
		Paths.Reserve(Helper.Num());
		for (int32 Index = 0; Index < Helper.Num(); ++Index)
		{
			UObject* Object = Inner->GetObjectPropertyValue(Helper.GetRawPtr(Index));
			if (const UCurveTable* Parent = Cast<UCurveTable>(Object))
			{
				Paths.Add(Parent->GetPathName());
			}
		}
		return Paths;
	}

	void AddRange(const FRealCurve* Curve, bool& bAny, float& TimeMin, float& TimeMax, float& ValueMin, float& ValueMax)
	{
		if (!Curve || Curve->GetNumKeys() == 0)
		{
			return;
		}

		float RowTimeMin = 0.f;
		float RowTimeMax = 0.f;
		float RowValueMin = 0.f;
		float RowValueMax = 0.f;
		Curve->GetTimeRange(RowTimeMin, RowTimeMax);
		Curve->GetValueRange(RowValueMin, RowValueMax);
		if (!bAny)
		{
			TimeMin = RowTimeMin;
			TimeMax = RowTimeMax;
			ValueMin = RowValueMin;
			ValueMax = RowValueMax;
			bAny = true;
			return;
		}

		TimeMin = FMath::Min(TimeMin, RowTimeMin);
		TimeMax = FMath::Max(TimeMax, RowTimeMax);
		ValueMin = FMath::Min(ValueMin, RowValueMin);
		ValueMax = FMath::Max(ValueMax, RowValueMax);
	}

	TSharedPtr<FJsonObject> InfoToJson(const UCurveTable* Table)
	{
		const ECurveTableMode Mode = Table->GetCurveTableMode();
		bool bAnyRange = false;
		float TimeMin = 0.f;
		float TimeMax = 0.f;
		float ValueMin = 0.f;
		float ValueMax = 0.f;
		for (const TPair<FName, FRealCurve*>& Pair : Table->GetRowMap())
		{
			AddRange(Pair.Value, bAnyRange, TimeMin, TimeMax, ValueMin, ValueMax);
		}

		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Table->GetPathName());
		Payload->SetStringField(TEXT("mode"), ModeName(Mode));
		Payload->SetNumberField(TEXT("row_count"), Table->GetRowMap().Num());
		Payload->SetNumberField(TEXT("time_min"), TimeMin);
		Payload->SetNumberField(TEXT("time_max"), TimeMax);
		Payload->SetNumberField(TEXT("value_min"), ValueMin);
		Payload->SetNumberField(TEXT("value_max"), ValueMax);
		if (const UCompositeCurveTable* Composite = Cast<UCompositeCurveTable>(Table))
		{
			Payload->SetBoolField(TEXT("composite"), true);
			TArray<TSharedPtr<FJsonValue>> Parents;
			for (const FString& Parent : ParentPaths(Composite))
			{
				Parents.Add(MakeShared<FJsonValueString>(Parent));
			}
			Payload->SetArrayField(TEXT("parents"), Parents);
		}
		return Payload;
	}

	TSharedPtr<FJsonObject> RowToJson(
		FName Name,
		const FRealCurve* Curve,
		ECurveTableMode Mode,
		int32 Offset = 0,
		int32 Limit = 0,
		int32* OutTotal = nullptr)
	{
		TSharedPtr<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("name"), Name.ToString());
		Object->SetStringField(TEXT("pre"), FUnrealMCPUtils::RichCurveExtrapolationToString(Curve->PreInfinityExtrap));
		Object->SetStringField(TEXT("post"), FUnrealMCPUtils::RichCurveExtrapolationToString(Curve->PostInfinityExtrap));
		if (Curve->DefaultValue == MAX_flt)
		{
			Object->SetField(TEXT("default"), MakeShared<FJsonValueNull>());
		}
		else
		{
			Object->SetNumberField(TEXT("default"), Curve->DefaultValue);
		}

		const int32 Total = Curve->GetNumKeys();
		if (OutTotal)
		{
			*OutTotal = Total;
		}
		const int32 Start = FMath::Clamp(Offset, 0, Total);
		const int32 End = Limit > 0 ? FMath::Min(Total, Start + Limit) : Total;
		TArray<TSharedPtr<FJsonValue>> Keys;
		Keys.Reserve(FMath::Max(0, End - Start));
		if (Mode == ECurveTableMode::SimpleCurves)
		{
			const FSimpleCurve* Simple = static_cast<const FSimpleCurve*>(Curve);
			Object->SetStringField(TEXT("interp"), FUnrealMCPUtils::RichCurveInterpToString(Simple->GetKeyInterpMode()));
			const TArray<FSimpleCurveKey>& CurveKeys = Simple->GetConstRefOfKeys();
			for (int32 Index = Start; Index < End; ++Index)
			{
				TSharedPtr<FJsonObject> KeyObject = MakeShared<FJsonObject>();
				KeyObject->SetNumberField(TEXT("time"), CurveKeys[Index].Time);
				KeyObject->SetNumberField(TEXT("value"), CurveKeys[Index].Value);
				Keys.Add(MakeShared<FJsonValueObject>(KeyObject));
			}
		}
		else
		{
			const FRichCurve* Rich = static_cast<const FRichCurve*>(Curve);
			const TArray<FRichCurveKey>& CurveKeys = Rich->GetConstRefOfKeys();
			for (int32 Index = Start; Index < End; ++Index)
			{
				Keys.Add(MakeShared<FJsonValueObject>(FUnrealMCPUtils::RichCurveKeyToJson(CurveKeys[Index])));
			}
		}
		Object->SetArrayField(TEXT("keys"), Keys);
		return Object;
	}

	TSharedPtr<FJsonObject> RowResult(const UCurveTable* Table, FName Name)
	{
		const FRealCurve* Curve = Table->FindCurveUnchecked(Name);
		TSharedPtr<FJsonObject> Payload = Curve
			? RowToJson(Name, Curve, Table->GetCurveTableMode())
			: MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Table->GetPathName());
		Payload->SetStringField(TEXT("mode"), ModeName(Table->GetCurveTableMode()));
		return Payload;
	}

	bool FindRow(const UCurveTable* Table, FName Name, FName& OutStoredName, const FRealCurve*& OutCurve)
	{
		OutCurve = nullptr;
		if (const FRealCurve* const* Found = Table->GetRowMap().Find(Name))
		{
			OutStoredName = Name;
			OutCurve = *Found;
			return OutCurve != nullptr;
		}
		return false;
	}

	TArray<FName> SortedNames(const UCurveTable* Table)
	{
		TArray<FName> Names;
		Table->GetRowMap().GenerateKeyArray(Names);
		Names.Sort([](const FName& A, const FName& B)
		{
			return A.ToString().Compare(B.ToString(), ESearchCase::IgnoreCase) < 0;
		});
		return Names;
	}

	bool ResolveWriteMode(
		const UCurveTable* Table,
		const TSharedPtr<FJsonObject>& Params,
		ECurveTableMode& OutMode,
		FString& OutCode,
		FString& OutError)
	{
		bool bPresent = false;
		FString Text;
		if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("mode"), bPresent, Text, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}

		const ECurveTableMode Current = Table->GetCurveTableMode();
		if (Current == ECurveTableMode::Empty)
		{
			if (!bPresent)
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("mode is required when the curve table is empty");
				return false;
			}
			if (!ParseMode(Text, OutMode, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			return true;
		}

		if (bPresent)
		{
			ECurveTableMode Requested = ECurveTableMode::Empty;
			if (!ParseMode(Text, Requested, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			if (Requested != Current)
			{
				OutCode = TEXT("ModeMismatch");
				OutError = FString::Printf(TEXT("Curve table mode is %s"), ModeName(Current));
				return false;
			}
		}

		OutMode = Current;
		return true;
	}

	bool ParseKeys(
		const TSharedPtr<FJsonObject>& Object,
		RowWrite& Write,
		FString& OutCode,
		FString& OutError)
	{
		const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
		if (!Object->TryGetArrayField(TEXT("keys"), Keys) || Keys == nullptr)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Row '%s' requires a keys array"), *Write.NameText);
			return false;
		}

		if (Write.bRich)
		{
			Write.RichKeys.Reserve(Keys->Num());
		}
		else
		{
			Write.SimpleKeys.Reserve(Keys->Num());
		}

		for (int32 Index = 0; Index < Keys->Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* KeyObject = nullptr;
			if (!(*Keys)[Index].IsValid() || !(*Keys)[Index]->TryGetObject(KeyObject) || KeyObject == nullptr || !KeyObject->IsValid())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Row '%s' key %d must be an object"), *Write.NameText, Index);
				return false;
			}

			if (!Write.bRich)
			{
				for (const TCHAR* Field : RichKeyFields)
				{
					if ((*KeyObject)->HasField(Field))
					{
						OutCode = TEXT("ModeMismatch");
						OutError = FString::Printf(
							TEXT("Row '%s' key %d uses rich curve fields on a simple curve table"),
							*Write.NameText,
							Index);
						return false;
					}
				}

				bool bPresent = false;
				double Time = 0.0;
				double Value = 0.0;
				if (!FUnrealMCPUtils::TryReadPresentNumber(*KeyObject, TEXT("time"), bPresent, Time, OutError) || !bPresent
					|| !FUnrealMCPUtils::TryReadPresentNumber(*KeyObject, TEXT("value"), bPresent, Value, OutError) || !bPresent)
				{
					OutCode = TEXT("InvalidRequest");
					if (OutError.IsEmpty())
					{
						OutError = TEXT("time and value are required");
					}
					OutError = FString::Printf(TEXT("Row '%s' key %d: %s"), *Write.NameText, Index, *OutError);
					return false;
				}
				Write.SimpleKeys.Add(FSimpleCurveKey(static_cast<float>(Time), static_cast<float>(Value)));
				continue;
			}

			FRichCurveKey Key;
			if (!FUnrealMCPUtils::ParseRichCurveKey(*KeyObject, Key, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Row '%s' key %d: %s"), *Write.NameText, Index, *OutError);
				return false;
			}
			Write.RichKeys.Add(Key);
		}

		if (Write.bRich)
		{
			Write.RichKeys.Sort([](const FRichCurveKey& A, const FRichCurveKey& B)
			{
				return A.Time < B.Time;
			});
			for (int32 Index = 1; Index < Write.RichKeys.Num(); ++Index)
			{
				if (FMath::IsNearlyEqual(Write.RichKeys[Index].Time, Write.RichKeys[Index - 1].Time, KINDA_SMALL_NUMBER))
				{
					OutCode = TEXT("DuplicateTime");
					OutError = FString::Printf(TEXT("Duplicate time %g on row '%s'"), Write.RichKeys[Index].Time, *Write.NameText);
					return false;
				}
			}
		}
		else
		{
			Write.SimpleKeys.Sort([](const FSimpleCurveKey& A, const FSimpleCurveKey& B)
			{
				return A.Time < B.Time;
			});
			for (int32 Index = 1; Index < Write.SimpleKeys.Num(); ++Index)
			{
				if (FMath::IsNearlyEqual(Write.SimpleKeys[Index].Time, Write.SimpleKeys[Index - 1].Time, KINDA_SMALL_NUMBER))
				{
					OutCode = TEXT("DuplicateTime");
					OutError = FString::Printf(TEXT("Duplicate time %g on row '%s'"), Write.SimpleKeys[Index].Time, *Write.NameText);
					return false;
				}
			}
		}
		return true;
	}

	bool ParseRowObject(
		const TSharedPtr<FJsonObject>& Object,
		ECurveTableMode Mode,
		RowWrite& OutWrite,
		FString& OutCode,
		FString& OutError)
	{
		if (!Object.IsValid())
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("Row must be an object");
			return false;
		}

		FString NameText;
		if (!Object->TryGetStringField(TEXT("name"), NameText))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("Row name is required");
			return false;
		}
		if (!MakeRowName(NameText, OutWrite.Name, OutError))
		{
			OutCode = TEXT("InvalidRequest");
			return false;
		}
		OutWrite.NameText = NameText;
		OutWrite.bRich = Mode == ECurveTableMode::RichCurves;

		if (OutWrite.bRich && Object->HasField(TEXT("interp")))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("Row '%s' interp applies only to a simple curve"), *NameText);
			return false;
		}
		if (!OutWrite.bRich && Object->HasField(TEXT("interp")))
		{
			ERichCurveInterpMode Interp = RCIM_Linear;
			if (!FUnrealMCPUtils::ReadRichCurveInterpField(Object, TEXT("interp"), RCIM_Linear, Interp, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Row '%s': %s"), *NameText, *OutError);
				return false;
			}
			if (Interp == RCIM_Cubic)
			{
				OutCode = TEXT("ModeMismatch");
				OutError = TEXT("cubic interpolation requires a rich curve table");
				return false;
			}
			OutWrite.bSetInterp = true;
			OutWrite.Interp = Interp;
		}

		if (!ParseKeys(Object, OutWrite, OutCode, OutError))
		{
			return false;
		}

		if (Object->HasField(TEXT("pre")) || Object->HasField(TEXT("post")))
		{
			ERichCurveExtrapolation Pre = RCCE_Constant;
			ERichCurveExtrapolation Post = RCCE_Constant;
			if (!FUnrealMCPUtils::ReadRichCurveExtrapolationField(Object, TEXT("pre"), RCCE_Constant, Pre, OutError)
				|| !FUnrealMCPUtils::ReadRichCurveExtrapolationField(Object, TEXT("post"), RCCE_Constant, Post, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Row '%s': %s"), *NameText, *OutError);
				return false;
			}
			OutWrite.bSetPre = Object->HasField(TEXT("pre"));
			OutWrite.bSetPost = Object->HasField(TEXT("post"));
			OutWrite.Pre = Pre;
			OutWrite.Post = Post;
		}

		if (Object->HasField(TEXT("default")))
		{
			OutWrite.bSetDefault = true;
			const TSharedPtr<FJsonValue> Field = Object->TryGetField(TEXT("default"));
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
					OutError = FString::Printf(TEXT("Row '%s' default must be finite"), *NameText);
					return false;
				}
				OutWrite.DefaultValue = static_cast<float>(Number);
			}
			else
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Row '%s' default must be a number or null"), *NameText);
				return false;
			}
		}
		return true;
	}

	bool ParseRows(
		const TArray<TSharedPtr<FJsonValue>>& Rows,
		ECurveTableMode Mode,
		TArray<RowWrite>& OutWrites,
		FString& OutCode,
		FString& OutError)
	{
		OutWrites.Reset();
		OutWrites.Reserve(Rows.Num());
		TSet<FName> Seen;
		for (int32 Index = 0; Index < Rows.Num(); ++Index)
		{
			const TSharedPtr<FJsonObject>* Object = nullptr;
			if (!Rows[Index].IsValid() || !Rows[Index]->TryGetObject(Object) || Object == nullptr || !Object->IsValid())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("Row %d must be an object"), Index);
				return false;
			}

			RowWrite Write;
			if (!ParseRowObject(*Object, Mode, Write, OutCode, OutError))
			{
				return false;
			}
			if (Seen.Contains(Write.Name))
			{
				OutCode = TEXT("DuplicateRow");
				OutError = FString::Printf(TEXT("Duplicate row name '%s'"), *Write.NameText);
				return false;
			}
			Seen.Add(Write.Name);
			OutWrites.Add(MoveTemp(Write));
		}
		return true;
	}

	void ApplyCurve(FRealCurve* Curve, const RowWrite& Write)
	{
		if (Write.bRich)
		{
			static_cast<FRichCurve*>(Curve)->SetKeys(Write.RichKeys);
		}
		else
		{
			FSimpleCurve* Simple = static_cast<FSimpleCurve*>(Curve);
			Simple->SetKeys(Write.SimpleKeys);
			if (Write.bSetInterp)
			{
				Simple->SetKeyInterpMode(Write.Interp);
			}
		}
		if (Write.bSetPre)
		{
			Curve->PreInfinityExtrap = Write.Pre;
		}
		if (Write.bSetPost)
		{
			Curve->PostInfinityExtrap = Write.Post;
		}
		if (Write.bSetDefault)
		{
			if (Write.bClearDefault)
			{
				Curve->ClearDefaultValue();
			}
			else
			{
				Curve->SetDefaultValue(Write.DefaultValue);
			}
		}
	}

	bool SimpleEqual(const FSimpleCurve& A, const FSimpleCurve& B)
	{
		if (A.GetKeyInterpMode() != B.GetKeyInterpMode()
			|| A.PreInfinityExtrap != B.PreInfinityExtrap
			|| A.PostInfinityExtrap != B.PostInfinityExtrap
			|| !FUnrealMCPUtils::DefaultsEqual(A.DefaultValue, B.DefaultValue))
		{
			return false;
		}

		const TArray<FSimpleCurveKey>& KeysA = A.GetConstRefOfKeys();
		const TArray<FSimpleCurveKey>& KeysB = B.GetConstRefOfKeys();
		if (KeysA.Num() != KeysB.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < KeysA.Num(); ++Index)
		{
			if (KeysA[Index] != KeysB[Index])
			{
				return false;
			}
		}
		return true;
	}

	bool RowMatches(const FRealCurve* Existing, const RowWrite& Write)
	{
		if (!Existing)
		{
			return false;
		}
		if (Write.bRich)
		{
			const FRichCurve& Rich = static_cast<const FRichCurve&>(*Existing);
			FRichCurve Proposed = Rich;
			ApplyCurve(&Proposed, Write);
			return Proposed == Rich && FUnrealMCPUtils::DefaultsEqual(Proposed.DefaultValue, Rich.DefaultValue);
		}

		const FSimpleCurve& Simple = static_cast<const FSimpleCurve&>(*Existing);
		FSimpleCurve Proposed = Simple;
		ApplyCurve(&Proposed, Write);
		return SimpleEqual(Proposed, Simple);
	}

	void ApplyRow(UCurveTable* Table, const RowWrite& Write)
	{
		FRealCurve* Curve = Table->FindCurveUnchecked(Write.Name);
		if (!Curve)
		{
			Curve = Write.bRich
				? static_cast<FRealCurve*>(&Table->AddRichCurve(Write.Name))
				: static_cast<FRealCurve*>(&Table->AddSimpleCurve(Write.Name));
		}
		ApplyCurve(Curve, Write);
	}

	void CopyCurve(FRealCurve& Dest, const FRealCurve& Source, bool bRich)
	{
		Dest.PreInfinityExtrap = Source.PreInfinityExtrap;
		Dest.PostInfinityExtrap = Source.PostInfinityExtrap;
		Dest.DefaultValue = Source.DefaultValue;
		if (bRich)
		{
			static_cast<FRichCurve&>(Dest).SetKeys(static_cast<const FRichCurve&>(Source).GetCopyOfKeys());
			return;
		}

		FSimpleCurve& SimpleDest = static_cast<FSimpleCurve&>(Dest);
		const FSimpleCurve& SimpleSource = static_cast<const FSimpleCurve&>(Source);
		SimpleDest.SetKeys(SimpleSource.GetCopyOfKeys());
		SimpleDest.SetKeyInterpMode(SimpleSource.GetKeyInterpMode());
	}

	bool CaptureRows(
		const UCurveTable* Table,
		const TSet<FName>& Skip,
		const TMap<FName, FName>* Rename,
		TArray<KeptRow>& OutRows,
		FString& OutError)
	{
		OutRows.Reset();
		for (const TPair<FName, FRealCurve*>& Pair : Table->GetRowMap())
		{
			if (Skip.Contains(Pair.Key) || !Pair.Value)
			{
				continue;
			}
			FIndexedCurve* Copy = Pair.Value->Duplicate();
			if (!Copy)
			{
				OutError = FString::Printf(TEXT("Failed to copy row '%s'"), *Pair.Key.ToString());
				return false;
			}
			KeptRow& Kept = OutRows.AddDefaulted_GetRef();
			Kept.Name = Pair.Key;
			if (Rename)
			{
				if (const FName* NewName = Rename->Find(Pair.Key))
				{
					Kept.Name = *NewName;
				}
			}
			Kept.Curve.Reset(static_cast<FRealCurve*>(Copy));
		}
		return true;
	}

	void RestoreRows(UCurveTable* Table, TArray<KeptRow>& Rows, bool bRich)
	{
		Table->EmptyTable();
		for (KeptRow& Row : Rows)
		{
			if (!Row.Curve.IsValid())
			{
				continue;
			}
			FRealCurve* Dest = bRich
				? static_cast<FRealCurve*>(&Table->AddRichCurve(Row.Name))
				: static_cast<FRealCurve*>(&Table->AddSimpleCurve(Row.Name));
			CopyCurve(*Dest, *Row.Curve, bRich);
		}
	}

	void Broadcast(UCurveTable* Table, FCurveTableEditorUtils::ECurveTableChangeInfo Info, bool bPre)
	{
		if (bPre)
		{
			FCurveTableEditorUtils::BroadcastPreChange(Table, Info);
			return;
		}
		Table->OnCurveTableChanged().Broadcast();
		FCurveTableEditorUtils::BroadcastPostChange(Table, Info);
	}

	bool ReadNames(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, TArray<FName>& OutNames, FString& OutCode, FString& OutError)
	{
		OutNames.Reset();
		if (!Params.IsValid() || !Params->HasField(Key))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s is required"), Key);
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Params->TryGetArrayField(Key, Values) || Values == nullptr)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must be an array"), Key);
			return false;
		}
		if (Values->Num() == 0)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = FString::Printf(TEXT("%s must contain at least one row name"), Key);
			return false;
		}

		TSet<FName> Seen;
		for (int32 Index = 0; Index < Values->Num(); ++Index)
		{
			FString Text;
			if (!(*Values)[Index].IsValid() || !(*Values)[Index]->TryGetString(Text))
			{
				OutCode = TEXT("InvalidRequest");
				OutError = FString::Printf(TEXT("%s[%d] must be a string"), Key, Index);
				return false;
			}
			FName Name;
			if (!MakeRowName(Text, Name, OutError))
			{
				OutCode = TEXT("InvalidRequest");
				return false;
			}
			if (Seen.Contains(Name))
			{
				OutCode = TEXT("DuplicateRow");
				OutError = FString::Printf(TEXT("Duplicate row name '%s'"), *Text);
				return false;
			}
			Seen.Add(Name);
			OutNames.Add(Name);
		}
		return true;
	}
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("create")) return HandleCreate(Params);
	if (Method == TEXT("get_info")) return HandleGetInfo(Params);
	if (Method == TEXT("list_rows")) return HandleListRows(Params);
	if (Method == TEXT("find_rows")) return HandleFindRows(Params);
	if (Method == TEXT("get_row")) return HandleGetRow(Params);
	if (Method == TEXT("set_row")) return HandleSetRow(Params);
	if (Method == TEXT("set_rows")) return HandleSetRows(Params);
		if (Method == TEXT("remove_rows")) return HandleRemoveRows(Params);
	if (Method == TEXT("rename_row")) return HandleRenameRow(Params);
	if (Method == TEXT("eval")) return HandleEval(Params);
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleCreate(const TSharedPtr<FJsonObject>& Params) const
{
	const bool bHasRows = Params.IsValid() && Params->HasField(TEXT("rows"));
	bool bHasMode = false;
	FString ModeText;
	FString Error;
	if (!FUnrealMCPUtils::TryReadPresentString(Params, TEXT("mode"), bHasMode, ModeText, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	ECurveTableMode Mode = ECurveTableMode::Empty;
	TArray<_CurveTableHandler::RowWrite> Writes;
	if (bHasRows)
	{
		const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
		if (!Params->TryGetArrayField(TEXT("rows"), Rows) || Rows == nullptr)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rows must be an array"));
		}
		if (Rows->Num() == 0)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rows must contain at least one row"));
		}
		if (!bHasMode)
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mode is required when rows are provided"));
		}
		if (!_CurveTableHandler::ParseMode(ModeText, Mode, Error))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
		}
		FString Code;
		if (!_CurveTableHandler::ParseRows(*Rows, Mode, Writes, Code, Error))
		{
			return FUnrealMCPResult::Error(Code, Error);
		}
	}
	else if (bHasMode)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("mode applies only when rows are provided"));
	}

	FString Code;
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

	UCurveTable* Table = NewObject<UCurveTable>(Package, *Parsed.AssetName, RF_Public | RF_Standalone | RF_Transactional);
	if (!Table)
	{
		return FUnrealMCPResult::Error(TEXT("CreateFailed"), TEXT("Failed to create Curve Table"));
	}

	if (Writes.Num() > 0)
	{
		_CurveTableHandler::Broadcast(Table, FCurveTableEditorUtils::ECurveTableChangeInfo::RowList, true);
		for (const _CurveTableHandler::RowWrite& Write : Writes)
		{
			_CurveTableHandler::ApplyRow(Table, Write);
		}
		_CurveTableHandler::Broadcast(Table, FCurveTableEditorUtils::ECurveTableChangeInfo::RowList, false);
	}

	FUnrealMCPUtils::RegisterCreatedAsset(Table);
	const FUnrealMCPResult Saved = FUnrealMCPUtils::FinishAssetWrite(Table, Params, _CurveTableHandler::InfoToJson(Table), true);
	if (!Saved.bOk)
	{
		FUnrealMCPUtils::DiscardNewAsset(Table);
	}
	return Saved;
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleGetInfo(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UCurveTable* Table = _CurveTableHandler::Load(Params, Code, Error);
	if (!Table)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	return FUnrealMCPResult::Ok(_CurveTableHandler::InfoToJson(Table));
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleListRows(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UCurveTable* Table = _CurveTableHandler::Load(Params, Code, Error);
	if (!Table)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const bool bIncludeKeys = FUnrealMCPUtils::GetBoolParam(Params, TEXT("include_keys"), false);
	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 Limit = 200;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 200, 0, 2000, Limit, LimitError))
	{
		return LimitError;
	}
	const TArray<FName> Names = _CurveTableHandler::SortedNames(Table);
	const int32 Total = Names.Num();
	const int32 Start = FMath::Clamp(Offset, 0, Total);
	const int32 End = Limit <= 0 ? Total : FMath::Min(Total, Start + Limit);
	const ECurveTableMode Mode = Table->GetCurveTableMode();

	TArray<TSharedPtr<FJsonValue>> Rows;
	Rows.Reserve(FMath::Max(0, End - Start));
	for (int32 Index = Start; Index < End; ++Index)
	{
		const FName Name = Names[Index];
		if (!bIncludeKeys)
		{
			Rows.Add(MakeShared<FJsonValueString>(Name.ToString()));
			continue;
		}
		const FRealCurve* Curve = Table->FindCurveUnchecked(Name);
		if (Curve)
		{
			Rows.Add(MakeShared<FJsonValueObject>(_CurveTableHandler::RowToJson(Name, Curve, Mode)));
		}
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Table->GetPathName());
	Payload->SetStringField(TEXT("mode"), _CurveTableHandler::ModeName(Mode));
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Rows.Num());
	Payload->SetBoolField(TEXT("truncated"), Start + Rows.Num() < Total);
	Payload->SetBoolField(TEXT("total_exact"), true);
	Payload->SetArrayField(TEXT("rows"), Rows);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleFindRows(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UCurveTable* Table = _CurveTableHandler::Load(Params, Code, Error);
	if (!Table)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bHasTime = false;
	double Time = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("time"), bHasTime, Time, Error) || !bHasTime)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("time is required") : Error);
	}
	bool bHasValue = false;
	double Wanted = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("value"), bHasValue, Wanted, Error) || !bHasValue)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("value is required") : Error);
	}
	if (!FMath::IsFinite(Time) || !FMath::IsFinite(Wanted))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("time and value must be finite"));
	}

	double Tolerance = 1e-4;
	FUnrealMCPResult ParamReadError0;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("tolerance"), 1e-4, 0.0, 1e6, Tolerance, ParamReadError0))
	{
		return ParamReadError0;
	}
	const FString RowFilter = FUnrealMCPUtils::GetStringParam(Params, TEXT("row"));
	int32 Offset = 0;
	int32 Limit = 50;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 50, 500, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	int32 MaxRows = 5000;
	FUnrealMCPResult ParamReadError1;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("max_rows"), 5000, 1, 100000, MaxRows, ParamReadError1))
	{
		return ParamReadError1;
	}
	const double Started = FPlatformTime::Seconds();
	double MaxSeconds = 10.0;
	FUnrealMCPResult ParamReadError2;
	if (!FUnrealMCPUtils::ReadNumberRange(
			Params, TEXT("max_seconds"), 10.0, 0.1, 120.0, MaxSeconds, ParamReadError2))
	{
		return ParamReadError2;
	}
	const double Deadline = Started + MaxSeconds;

	const TArray<FName> Names = _CurveTableHandler::SortedNames(Table);
	const int32 ScanCount = FMath::Min(Names.Num(), MaxRows);
	TArray<TSharedPtr<FJsonValue>> Matches;
	int32 Total = 0;
	int32 Scanned = 0;
	FString Stopped;
	for (int32 Index = 0; Index < ScanCount; ++Index)
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			Stopped = TEXT("time");
			break;
		}
		const FName Name = Names[Index];
		++Scanned;
		if (!RowFilter.IsEmpty() && !Name.ToString().Contains(RowFilter, ESearchCase::IgnoreCase))
		{
			continue;
		}
		const FRealCurve* Curve = Table->FindCurveUnchecked(Name);
		if (!Curve)
		{
			continue;
		}
		const float Value = Curve->Eval(static_cast<float>(Time));
		if (!FMath::IsNearlyEqual(Value, static_cast<float>(Wanted), static_cast<float>(Tolerance)))
		{
			continue;
		}
		const int32 MatchIndex = Total++;
		if (MatchIndex < Offset || MatchIndex >= Offset + Limit)
		{
			continue;
		}
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("row"), Name.ToString());
		Row->SetNumberField(TEXT("time"), Time);
		Row->SetNumberField(TEXT("value"), Value);
		Matches.Add(MakeShared<FJsonValueObject>(Row));
	}
	if (Stopped.IsEmpty() && Names.Num() > ScanCount)
	{
		Stopped = TEXT("rows");
	}

	const ECurveTableMode Mode = Table->GetCurveTableMode();
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Table->GetPathName());
	Payload->SetStringField(TEXT("mode"), _CurveTableHandler::ModeName(Mode));
	Payload->SetNumberField(TEXT("time"), Time);
	Payload->SetNumberField(TEXT("value"), Wanted);
	Payload->SetNumberField(TEXT("tolerance"), Tolerance);
	Payload->SetStringField(TEXT("row_filter"), RowFilter);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetBoolField(TEXT("total_exact"), Stopped.IsEmpty());
	Payload->SetNumberField(TEXT("offset"), FMath::Min(Offset, Total));
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Matches.Num());
	Payload->SetBoolField(TEXT("truncated"), FMath::Min(Offset, Total) + Matches.Num() < Total);
	Payload->SetNumberField(TEXT("scanned_rows"), Scanned);
	Payload->SetNumberField(TEXT("max_rows"), MaxRows);
	Payload->SetBoolField(TEXT("scan_truncated"), !Stopped.IsEmpty());
	Payload->SetStringField(TEXT("stopped_reason"), Stopped);
	Payload->SetNumberField(TEXT("elapsed_ms"), (FPlatformTime::Seconds() - Started) * 1000.0);
	Payload->SetArrayField(TEXT("rows"), Matches);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleGetRow(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UCurveTable* Table = _CurveTableHandler::Load(Params, Code, Error);
	if (!Table)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName Name;
	if (!_CurveTableHandler::MakeRowName(FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	FName StoredName;
	const FRealCurve* Curve = nullptr;
	if (!_CurveTableHandler::FindRow(Table, Name, StoredName, Curve))
	{
		return FUnrealMCPResult::Error(
			TEXT("RowNotFound"),
			FString::Printf(TEXT("Row '%s' was not found"), *Name.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("row"),
				Name.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					_CurveTableHandler::RowCandidates(Table),
					Name.ToString(),
					5)));
	}
	int32 Offset = 0;
	int32 Limit = 0;
	FUnrealMCPResult PageReadError;
	if (!FUnrealMCPUtils::ReadPage(
			Params, 0, 2000, Offset, Limit, PageReadError))
	{
		return PageReadError;
	}
	const ECurveTableMode Mode = Table->GetCurveTableMode();
	int32 Total = 0;
	TSharedPtr<FJsonObject> Payload = _CurveTableHandler::RowToJson(StoredName, Curve, Mode, Offset, Limit, &Total);
	Payload->SetStringField(TEXT("path"), Table->GetPathName());
	Payload->SetStringField(TEXT("mode"), _CurveTableHandler::ModeName(Mode));
	const TArray<TSharedPtr<FJsonValue>>* Keys = nullptr;
	const int32 Count = Payload->TryGetArrayField(TEXT("keys"), Keys) && Keys ? Keys->Num() : 0;
	const int32 EffectiveOffset = FMath::Min(Offset, Total);
	Payload->SetNumberField(TEXT("total"), Total);
	Payload->SetNumberField(TEXT("offset"), EffectiveOffset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Count);
	Payload->SetBoolField(TEXT("truncated"), EffectiveOffset + Count < Total);
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleSetRow(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UCurveTable* Table = _CurveTableHandler::Load(Params, Code, Error);
	if (!Table)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FUnrealMCPResult CompositeError = _CurveTableHandler::RejectComposite(Table);
	if (!CompositeError.bOk)
	{
		return CompositeError;
	}

	ECurveTableMode Mode = ECurveTableMode::Empty;
	if (!_CurveTableHandler::ResolveWriteMode(Table, Params, Mode, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<_CurveTableHandler::RowWrite> Writes;
	TArray<TSharedPtr<FJsonValue>> Rows;
	Rows.Add(MakeShared<FJsonValueObject>(Params));
	if (!_CurveTableHandler::ParseRows(Rows, Mode, Writes, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	const _CurveTableHandler::RowWrite& Write = Writes[0];
	if (_CurveTableHandler::RowMatches(Table->FindCurveUnchecked(Write.Name), Write))
	{
		TSharedPtr<FJsonObject> Payload = _CurveTableHandler::RowResult(Table, Write.Name);
		Payload->SetBoolField(TEXT("ok"), true);
		Payload->SetBoolField(TEXT("partial"), false);
		FUnrealMCPUtils::AddWriteStateJson(
			Payload, Table, FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Table, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const auto Info = FCurveTableEditorUtils::ECurveTableChangeInfo::RowData;
	_CurveTableHandler::Broadcast(Table, Info, true);
	_CurveTableHandler::ApplyRow(Table, Write);
	_CurveTableHandler::Broadcast(Table, Info, false);
	return FUnrealMCPUtils::FinishAssetWrite(Table, Params, _CurveTableHandler::RowResult(Table, Write.Name));
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleSetRows(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UCurveTable* Table = _CurveTableHandler::Load(Params, Code, Error);
	if (!Table)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FUnrealMCPResult CompositeError = _CurveTableHandler::RejectComposite(Table);
	if (!CompositeError.bOk)
	{
		return CompositeError;
	}

	const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("rows"), Rows) || Rows == nullptr)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rows must be an array"));
	}
	if (Rows->Num() == 0)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("rows must contain at least one row"));
	}
	if (Rows->Num() > _CurveTableHandler::MaxBatchRows)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("rows contains %d entries; the limit is %d"), Rows->Num(), _CurveTableHandler::MaxBatchRows));
	}

	ECurveTableMode Mode = ECurveTableMode::Empty;
	if (!_CurveTableHandler::ResolveWriteMode(Table, Params, Mode, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	TArray<_CurveTableHandler::RowWrite> Writes;
	if (!_CurveTableHandler::ParseRows(*Rows, Mode, Writes, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	bool bChanged = false;
	for (const _CurveTableHandler::RowWrite& Write : Writes)
	{
		if (!_CurveTableHandler::RowMatches(Table->FindCurveUnchecked(Write.Name), Write))
		{
			bChanged = true;
			break;
		}
	}

	TArray<TSharedPtr<FJsonValue>> Names;
	Names.Reserve(Writes.Num());
	for (const _CurveTableHandler::RowWrite& Write : Writes)
	{
		Names.Add(MakeShared<FJsonValueString>(Write.Name.ToString()));
	}

	auto MakePayload = [&Table, &Names]()
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Table->GetPathName());
		Payload->SetStringField(TEXT("mode"), _CurveTableHandler::ModeName(Table->GetCurveTableMode()));
		Payload->SetNumberField(TEXT("row_count"), Table->GetRowMap().Num());
		Payload->SetNumberField(TEXT("count"), Names.Num());
		Payload->SetArrayField(TEXT("names"), Names);
		Payload->SetBoolField(TEXT("ok"), true);
		Payload->SetNumberField(TEXT("total"), Names.Num());
		Payload->SetNumberField(TEXT("succeeded"), Names.Num());
		Payload->SetNumberField(TEXT("failed"), 0);
		Payload->SetNumberField(TEXT("failed_count"), 0);
		Payload->SetBoolField(TEXT("partial"), false);
		return Payload;
	};

	if (!bChanged)
	{
		TSharedPtr<FJsonObject> Payload = MakePayload();
		Payload->SetBoolField(TEXT("ok"), true);
		Payload->SetBoolField(TEXT("partial"), false);
		FUnrealMCPUtils::AddWriteStateJson(
			Payload, Table, FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Table, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const auto Info = FCurveTableEditorUtils::ECurveTableChangeInfo::RowList;
	_CurveTableHandler::Broadcast(Table, Info, true);
	for (const _CurveTableHandler::RowWrite& Write : Writes)
	{
		_CurveTableHandler::ApplyRow(Table, Write);
	}
	_CurveTableHandler::Broadcast(Table, Info, false);
	return FUnrealMCPUtils::FinishAssetWrite(Table, Params, MakePayload());
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleRemoveRow(const TSharedPtr<FJsonObject>& Params) const
{
	TSharedPtr<FJsonObject> Batch = Params.IsValid() ? MakeShared<FJsonObject>(*Params) : MakeShared<FJsonObject>();
	FName Name;
	FString Error;
	if (!_CurveTableHandler::MakeRowName(FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	TArray<TSharedPtr<FJsonValue>> Names;
	Names.Add(MakeShared<FJsonValueString>(Name.ToString()));
	Batch->SetArrayField(TEXT("names"), Names);
	Batch->SetStringField(TEXT("missing"), TEXT("error"));
	return HandleRemoveRows(Batch);
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleRemoveRows(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UCurveTable* Table = _CurveTableHandler::Load(Params, Code, Error);
	if (!Table)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FUnrealMCPResult CompositeError = _CurveTableHandler::RejectComposite(Table);
	if (!CompositeError.bOk)
	{
		return CompositeError;
	}

	TArray<FName> Requested;
	if (!_CurveTableHandler::ReadNames(Params, TEXT("names"), Requested, Code, Error))
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	if (Requested.Num() > _CurveTableHandler::MaxBatchRows)
	{
		return FUnrealMCPResult::Error(
			TEXT("TooManyItems"),
			FString::Printf(TEXT("names contains %d entries; the limit is %d"), Requested.Num(), _CurveTableHandler::MaxBatchRows));
	}

	const FString Missing = FUnrealMCPUtils::GetStringParam(Params, TEXT("missing"), TEXT("skip")).ToLower();
	const bool bSkipMissing = Missing == TEXT("skip");
	if (!bSkipMissing && Missing != TEXT("error"))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("missing must be error or skip"));
	}

	TSet<FName> RemoveSet;
	TArray<TSharedPtr<FJsonValue>> Removed;
	for (const FName& Name : Requested)
	{
		if (!Table->FindCurveUnchecked(Name))
		{
			if (bSkipMissing)
			{
				continue;
			}
			return FUnrealMCPResult::Error(
			TEXT("RowNotFound"),
			FString::Printf(TEXT("Row '%s' was not found"), *Name.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("row"),
				Name.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					_CurveTableHandler::RowCandidates(Table),
					Name.ToString(),
					5)));
		}
		RemoveSet.Add(Name);
		Removed.Add(MakeShared<FJsonValueString>(Name.ToString()));
	}

	auto MakePayload = [&Table, &Removed, &RemoveSet]()
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("path"), Table->GetPathName());
		Payload->SetStringField(TEXT("mode"), _CurveTableHandler::ModeName(Table->GetCurveTableMode()));
		Payload->SetNumberField(TEXT("row_count"), Table->GetRowMap().Num());
		Payload->SetNumberField(TEXT("count"), RemoveSet.Num());
		Payload->SetNumberField(TEXT("removed_count"), Removed.Num());
		Payload->SetArrayField(TEXT("removed"), Removed);
		Payload->SetBoolField(TEXT("ok"), Removed.Num() == RemoveSet.Num());
		Payload->SetNumberField(TEXT("total"), RemoveSet.Num());
		Payload->SetNumberField(TEXT("succeeded"), Removed.Num());
		Payload->SetNumberField(TEXT("failed"), 0);
		Payload->SetNumberField(TEXT("failed_count"), 0);
		Payload->SetBoolField(TEXT("partial"), Removed.Num() > 0 && Removed.Num() < RemoveSet.Num());
		return Payload;
	};

	if (RemoveSet.Num() == 0)
	{
		TSharedPtr<FJsonObject> Payload = MakePayload();
		Payload->SetBoolField(TEXT("ok"), true);
		Payload->SetBoolField(TEXT("partial"), false);
		FUnrealMCPUtils::AddWriteStateJson(
			Payload, Table, FUnrealMCPUtils::GetBoolParam(Params, TEXT("save"), true), false);
		return FUnrealMCPResult::Ok(Payload);
	}

	const bool bRich = Table->GetCurveTableMode() == ECurveTableMode::RichCurves;
	TArray<_CurveTableHandler::KeptRow> Kept;
	if (!_CurveTableHandler::CaptureRows(Table, RemoveSet, nullptr, Kept, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Table, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const auto Info = FCurveTableEditorUtils::ECurveTableChangeInfo::RowList;
	_CurveTableHandler::Broadcast(Table, Info, true);
	_CurveTableHandler::RestoreRows(Table, Kept, bRich);
	_CurveTableHandler::Broadcast(Table, Info, false);
	return FUnrealMCPUtils::FinishAssetWrite(Table, Params, MakePayload());
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleRenameRow(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UCurveTable* Table = _CurveTableHandler::Load(Params, Code, Error);
	if (!Table)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}
	const FUnrealMCPResult CompositeError = _CurveTableHandler::RejectComposite(Table);
	if (!CompositeError.bOk)
	{
		return CompositeError;
	}

	FName Name;
	FName NewName;
	if (!_CurveTableHandler::MakeRowName(FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), Name, Error)
		|| !_CurveTableHandler::MakeRowName(FUnrealMCPUtils::GetStringParam(Params, TEXT("new_name")), NewName, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	if (Name == NewName)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("new_name is the same as name"));
	}
	if (!Table->FindCurveUnchecked(Name))
	{
		return FUnrealMCPResult::Error(
			TEXT("RowNotFound"),
			FString::Printf(TEXT("Row '%s' was not found"), *Name.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("row"),
				Name.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					_CurveTableHandler::RowCandidates(Table),
					Name.ToString(),
					5)));
	}
	if (Table->FindCurveUnchecked(NewName))
	{
		return FUnrealMCPResult::Error(TEXT("RowExists"), FString::Printf(TEXT("Row '%s' already exists"), *NewName.ToString()));
	}

	const bool bRich = Table->GetCurveTableMode() == ECurveTableMode::RichCurves;
	TMap<FName, FName> Rename;
	Rename.Add(Name, NewName);
	TArray<_CurveTableHandler::KeptRow> Kept;
	if (!_CurveTableHandler::CaptureRows(Table, TSet<FName>(), &Rename, Kept, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}

	if (!FUnrealMCPUtils::CheckoutForEdit(Table, Error))
	{
		return FUnrealMCPResult::Error(TEXT("CheckoutFailed"), Error);
	}

	const auto Info = FCurveTableEditorUtils::ECurveTableChangeInfo::RowList;
	_CurveTableHandler::Broadcast(Table, Info, true);
	_CurveTableHandler::RestoreRows(Table, Kept, bRich);
	_CurveTableHandler::Broadcast(Table, Info, false);

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Table->GetPathName());
	Payload->SetStringField(TEXT("mode"), _CurveTableHandler::ModeName(Table->GetCurveTableMode()));
	Payload->SetStringField(TEXT("name"), Name.ToString());
	Payload->SetStringField(TEXT("new_name"), NewName.ToString());
	return FUnrealMCPUtils::FinishAssetWrite(Table, Params, Payload);
}

FUnrealMCPResult FUnrealMCPCurveTableHandler::HandleEval(const TSharedPtr<FJsonObject>& Params) const
{
	FString Code;
	FString Error;
	UCurveTable* Table = _CurveTableHandler::Load(Params, Code, Error);
	if (!Table)
	{
		return FUnrealMCPResult::Error(Code, Error);
	}

	FName Name;
	if (!_CurveTableHandler::MakeRowName(FUnrealMCPUtils::GetStringParam(Params, TEXT("name")), Name, Error))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error);
	}
	bool bPresent = false;
	double Time = 0.0;
	if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("time"), bPresent, Time, Error) || !bPresent)
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("time is required") : Error);
	}

	const FRealCurve* Curve = Table->FindCurveUnchecked(Name);
	if (!Curve)
	{
		return FUnrealMCPResult::Error(
			TEXT("RowNotFound"),
			FString::Printf(TEXT("Row '%s' was not found"), *Name.ToString()),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("row"),
				Name.ToString(),
				FUnrealMCPUtils::SuggestNameMatches(
					_CurveTableHandler::RowCandidates(Table),
					Name.ToString(),
					5)));
	}

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("path"), Table->GetPathName());
	Payload->SetStringField(TEXT("name"), Name.ToString());
	Payload->SetNumberField(TEXT("time"), Time);
	Payload->SetNumberField(TEXT("value"), Curve->Eval(static_cast<float>(Time)));
	return FUnrealMCPResult::Ok(Payload);
}
