// Split from UnrealMCPUtils.cpp. Method definitions only; helpers stay in the main translation unit.

TSharedPtr<FJsonObject> FUnrealMCPUtils::StructToJson(const UScriptStruct* Struct, const void* Data)
{
	TSharedRef<FJsonObject> JsonObject = MakeShared<FJsonObject>();
	if (Struct && Data)
	{
		FJsonObjectConverter::UStructToJsonObject(Struct, Data, JsonObject, 0, 0);
	}
	return JsonObject;
}

bool FUnrealMCPUtils::StructPropertyToJson(
	const UScriptStruct* Struct,
	const void* Data,
	const FString& FieldName,
	TSharedPtr<FJsonValue>& OutValue,
	FString& OutError)
{
	OutValue.Reset();
	if (!Struct || !Data)
	{
		OutError = TEXT("Struct data is unavailable");
		return false;
	}
	const FProperty* Property = Struct->FindPropertyByName(FName(*FieldName));
	if (!Property)
	{
		OutError = FString::Printf(TEXT("Property '%s' was not found"), *FieldName);
		return false;
	}
	const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Data);
	OutValue = FJsonObjectConverter::UPropertyToJsonValue(
		const_cast<FProperty*>(Property), ValuePtr, 0, 0);
	if (!OutValue.IsValid())
	{
		OutError = FString::Printf(TEXT("Property '%s' could not be serialized"), *FieldName);
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::JsonToStruct(const TSharedPtr<FJsonObject>& Json, const UScriptStruct* Struct, void* Data, FString& OutError)
{
	if (!Json.IsValid() || !Struct || !Data)
	{
		OutError = TEXT("Invalid JSON or struct");
		return false;
	}
	if (!FJsonObjectConverter::JsonObjectToUStruct(Json.ToSharedRef(), Struct, Data, 0, 0))
	{
		OutError = TEXT("Failed to convert JSON to struct");
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::ApplyJsonFieldsToStruct(
	const TSharedPtr<FJsonObject>& Json,
	const UScriptStruct* Struct,
	void* Data,
	FString& OutError,
	TArray<FString>* OutAppliedFields)
{
	TArray<FProperty*> AppliedProperties;
	if (!_Utils::ApplyJsonFieldsToMemory(Json, Struct, Data, false, OutError, &AppliedProperties, nullptr))
	{
		return false;
	}
	if (OutAppliedFields)
	{
		for (const FProperty* Property : AppliedProperties)
		{
			OutAppliedFields->Add(Property->GetName());
		}
	}
	return true;
}

bool FUnrealMCPUtils::IsEditableObjectProperty(const FProperty* Property)
{
	return _Utils::PropertyIsEditableData(Property);
}

TArray<TSharedPtr<FJsonValue>> FUnrealMCPUtils::DescribeEditableProperties(const UClass* Class)
{
	TArray<TSharedPtr<FJsonValue>> Fields;
	if (!Class)
	{
		return Fields;
	}

	for (TFieldIterator<FProperty> It(Class, EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		if (!_Utils::PropertyIsEditableData(*It))
		{
			continue;
		}
		Fields.Add(MakeShareable(new FJsonValueObject(DescribeProperty(*It))));
	}
	return Fields;
}

bool FUnrealMCPUtils::EditableObjectToJson(const UObject* Object, TSharedPtr<FJsonObject>& OutJson, FString& OutError)
{
	OutJson = MakeShared<FJsonObject>();
	if (!Object)
	{
		OutError = TEXT("Invalid object");
		return false;
	}

	const int64 SkipFlags = CPF_Transient | CPF_Deprecated;
	if (!FJsonObjectConverter::UStructToJsonObject(Object->GetClass(), Object, OutJson.ToSharedRef(), CPF_Edit, SkipFlags))
	{
		OutError = FString::Printf(TEXT("Failed to export properties on %s"), *Object->GetClass()->GetName());
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::EditablePropertyToJson(
	const UObject* Object,
	const FString& FieldName,
	TSharedPtr<FJsonValue>& OutValue,
	FString& OutError)
{
	if (!Object)
	{
		OutError = TEXT("Invalid object");
		return false;
	}

	FProperty* Property = _Utils::FindStructFieldForJsonKey(Object->GetClass(), FieldName, OutError);
	if (!Property)
	{
		return false;
	}
	if (!_Utils::PropertyIsEditableData(Property))
	{
		OutError = FString::Printf(TEXT("Property '%s' is not editable"), *FieldName);
		return false;
	}

	const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Object);
	const int64 SkipFlags = CPF_Transient | CPF_Deprecated;
	OutValue = FJsonObjectConverter::UPropertyToJsonValue(Property, ValuePtr, CPF_Edit, SkipFlags);
	if (!OutValue.IsValid())
	{
		OutError = FString::Printf(TEXT("Failed to export property '%s'"), *FieldName);
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::PatchEditableObjectProperties(
	UObject* Object,
	const TSharedPtr<FJsonObject>& Json,
	FString& OutError,
	TArray<FString>* OutAppliedFields,
	bool bValidateOnly)
{
	if (!Object)
	{
		OutError = TEXT("Invalid object");
		return false;
	}

	UObject* Temp = NewObject<UObject>(GetTransientPackage(), Object->GetClass(), NAME_None, RF_Transient);
	if (!Temp)
	{
		OutError = TEXT("Failed to create a temporary object for validation");
		return false;
	}

	for (TFieldIterator<FProperty> It(Object->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		if (_Utils::PropertyIsEditableData(*It))
		{
			It->CopyCompleteValue_InContainer(Temp, Object);
		}
	}

	TArray<FProperty*> AppliedProperties;
	if (!_Utils::ApplyJsonFieldsToMemory(Json, Object->GetClass(), Temp, true, OutError, &AppliedProperties, Temp))
	{
		Temp->MarkPendingKill();
		return false;
	}

	if (bValidateOnly)
	{
		Temp->MarkPendingKill();
		return true;
	}

	PrepareTransactional(Object);
	for (FProperty* Property : AppliedProperties)
	{
		Property->CopyCompleteValue_InContainer(Object, Temp);
		FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
		Object->PostEditChangeProperty(Event);
		if (OutAppliedFields)
		{
			const FString PropertyName = Property->GetName();
			OutAppliedFields->Add(
				PropertyName.IsEmpty() ? PropertyName : FJsonObjectConverter::StandardizeCase(PropertyName));
		}
	}
	Temp->MarkPendingKill();
	return true;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::DescribeProperty(const FProperty* Property)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!Property)
	{
		return Json;
	}

	const FString PropertyName = Property->GetName();
	Json->SetStringField(TEXT("name"), PropertyName);
	Json->SetStringField(TEXT("authored_name"), Property->GetAuthoredName());
	Json->SetStringField(
		TEXT("json_name"),
		PropertyName.IsEmpty() ? PropertyName : FJsonObjectConverter::StandardizeCase(PropertyName));
	Json->SetStringField(TEXT("cpp_type"), Property->GetCPPType());
	Json->SetStringField(TEXT("property_class"), Property->GetClass()->GetName());
	Json->SetBoolField(TEXT("is_array"), Property->IsA<FArrayProperty>());
	Json->SetBoolField(TEXT("is_set"), Property->IsA<FSetProperty>());
	Json->SetBoolField(TEXT("is_map"), Property->IsA<FMapProperty>());
	Json->SetBoolField(TEXT("is_editable"), Property->HasAnyPropertyFlags(CPF_Edit));
	return Json;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::DescribeStruct(const UScriptStruct* Struct)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!Struct)
	{
		return Json;
	}

	Json->SetStringField(TEXT("struct"), Struct->GetPathName());
	Json->SetStringField(TEXT("name"), Struct->GetName());

	TArray<TSharedPtr<FJsonValue>> Fields;
	for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		Fields.Add(MakeShareable(new FJsonValueObject(DescribeProperty(*It))));
	}
	Json->SetArrayField(TEXT("fields"), Fields);
	return Json;
}

FString FUnrealMCPUtils::ExportPropertyValue(const FProperty* Property, const void* Container)
{
	if (!Property || !Container)
	{
		return FString();
	}

	FString Value;
	const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Container);
	Property->ExportTextItem(Value, ValuePtr, nullptr, nullptr, PPF_None);
	return Value;
}

TSharedPtr<FJsonValue> FUnrealMCPUtils::JsonValueFromExportText(const FProperty* Property, const FString& ExportText)
{
	if (Property->IsA<FBoolProperty>())
	{
		return MakeShareable(new FJsonValueBoolean(ExportText.ToBool()));
	}
	if (Property->IsA<FIntProperty>() || Property->IsA<FInt64Property>() || Property->IsA<FFloatProperty>() || Property->IsA<FByteProperty>())
	{
		if (ExportText.IsNumeric())
		{
			return MakeShareable(new FJsonValueNumber(FCString::Atod(*ExportText)));
		}
	}
	return MakeShareable(new FJsonValueString(ExportText));
}

FString FUnrealMCPUtils::JsonValueToImportText(const TSharedPtr<FJsonValue>& Value)
{
	if (!Value.IsValid())
	{
		return FString();
	}
	switch (Value->Type)
	{
	case EJson::Boolean:
		return Value->AsBool() ? TEXT("True") : TEXT("False");
	case EJson::Number:
		return FString::SanitizeFloat(Value->AsNumber());
	case EJson::String:
		return Value->AsString();
	case EJson::Object:
	case EJson::Array:
		{
			FString Out;
			TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
			FJsonSerializer::Serialize(Value, TEXT(""), Writer);
			return Out;
		}
	default:
		return FString();
	}
}

namespace _Utils
{
	TArray<FString> Utils_ClassPropertyNames(const UClass* Class)
	{
		TArray<FString> Names;
		if (Class)
		{
			for (TFieldIterator<FProperty> It(Class, EFieldIteratorFlags::IncludeSuper); It; ++It)
			{
				Names.Add((*It)->GetName());
			}
		}
		return Names;
	}
}

bool FUnrealMCPUtils::GetObjectPropertyJson(UObject* Object, const FString& PropertyName, TSharedPtr<FJsonValue>& OutValue, FString& OutError)
{
	if (!Object)
	{
		OutError = TEXT("Invalid object");
		return false;
	}

	FProperty* Property = Object->GetClass()->FindPropertyByName(*PropertyName);
	if (!Property)
	{
		OutError = FString::Printf(TEXT("Property '%s' not found on %s"), *PropertyName, *Object->GetClass()->GetName());
		OutError += SuggestNames(_Utils::Utils_ClassPropertyNames(Object->GetClass()), PropertyName);
		return false;
	}

	OutValue = JsonValueFromExportText(Property, ExportPropertyValue(Property, Object));
	return true;
}

bool FUnrealMCPUtils::ImportPropertyValue(const FProperty* Property, void* Container, UObject* Owner, const FString& ValueText, FString& OutError)
{
	if (!Property || !Container)
	{
		OutError = TEXT("Invalid property target");
		return false;
	}

	void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Container);
	FString ImportTextValue = ValueText;
	if (const FStructProperty* StructProperty = CastField<FStructProperty>(Property))
	{
		FString Converted;
		if (_Utils::Utils_StructJsonToImportText(StructProperty->Struct, ValueText, Converted))
		{
			ImportTextValue = Converted;
		}
	}
	const TCHAR* Result = Property->ImportText(*ImportTextValue, ValuePtr, PPF_None, Owner);
	if (!Result)
	{
		OutError = FString::Printf(TEXT("Failed to import property '%s' from '%s'"), *Property->GetName(), *ValueText);
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::SetObjectPropertiesFromJson(UObject* Object, const TSharedPtr<FJsonObject>& Values, FString& OutError)
{
	if (!Object || !Values.IsValid())
	{
		OutError = TEXT("Invalid object or values");
		return false;
	}

	for (const auto& Pair : Values->Values)
	{
		FProperty* Property = Object->GetClass()->FindPropertyByName(*Pair.Key);
		if (!Property)
		{
			OutError = FString::Printf(TEXT("Property '%s' not found on %s"), *Pair.Key, *Object->GetClass()->GetName());
			OutError += SuggestNames(_Utils::Utils_ClassPropertyNames(Object->GetClass()), Pair.Key);
			return false;
		}
		if (!ImportPropertyValue(Property, Object, Object, JsonValueToImportText(Pair.Value), OutError))
		{
			return false;
		}
	}
	return true;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::DumpObjectProperties(UObject* Object)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!Object)
	{
		return Json;
	}

	for (TFieldIterator<FProperty> It(Object->GetClass(), EFieldIteratorFlags::IncludeSuper); It; ++It)
	{
		FProperty* Property = *It;
		if (Property->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient | CPF_Deprecated))
		{
			continue;
		}
		if (Property->ArrayDim != 1)
		{
			continue;
		}
		Json->SetField(Property->GetName(), JsonValueFromExportText(Property, ExportPropertyValue(Property, Object)));
	}
	return Json;
}

bool FUnrealMCPUtils::ParsePinType(const FString& TypeName, const FString& Container, const FString& ValueType, FEdGraphPinType& OutPinType, FString& OutError)
{
	OutPinType.ResetToDefaults();

	const FString LowerContainer = Container.ToLower();
	if (LowerContainer == TEXT("array"))
	{
		OutPinType.ContainerType = EPinContainerType::Array;
	}
	else if (LowerContainer == TEXT("set"))
	{
		OutPinType.ContainerType = EPinContainerType::Set;
	}
	else if (LowerContainer == TEXT("map"))
	{
		OutPinType.ContainerType = EPinContainerType::Map;
	}

	auto AssignCategory = [&OutPinType](const FName Category, UObject* SubObject = nullptr, const FName SubCategory = NAME_None)
	{
		OutPinType.PinCategory = Category;
		OutPinType.PinSubCategory = SubCategory;
		OutPinType.PinSubCategoryObject = SubObject;
	};

	const FString LowerType = TypeName.ToLower();
	if (LowerType == TEXT("bool") || LowerType == TEXT("boolean"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Boolean);
	}
	else if (LowerType == TEXT("int") || LowerType == TEXT("int32") || LowerType == TEXT("integer"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Int);
	}
	else if (LowerType == TEXT("int64"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Int64);
	}
	else if (LowerType == TEXT("byte") || LowerType == TEXT("uint8"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Byte);
	}
	else if (LowerType == TEXT("float") || LowerType == TEXT("double"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Float);
	}
	else if (LowerType == TEXT("name"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Name);
	}
	else if (LowerType == TEXT("string") || LowerType == TEXT("str"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_String);
	}
	else if (LowerType == TEXT("text"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Text);
	}
	else if (LowerType == TEXT("vector") || TypeName == TEXT("FVector"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Struct, TBaseStructure<FVector>::Get());
	}
	else if (LowerType == TEXT("rotator") || TypeName == TEXT("FRotator"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Struct, TBaseStructure<FRotator>::Get());
	}
	else if (LowerType == TEXT("transform") || TypeName == TEXT("FTransform"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Struct, TBaseStructure<FTransform>::Get());
	}
	else if (LowerType == TEXT("linearcolor") || TypeName == TEXT("FLinearColor"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Struct, TBaseStructure<FLinearColor>::Get());
	}
	else if (LowerType == TEXT("vector2d") || TypeName == TEXT("FVector2D"))
	{
		AssignCategory(UEdGraphSchema_K2::PC_Struct, TBaseStructure<FVector2D>::Get());
	}
	else
	{
		FString ClassError;
		if (UClass* Class = ResolveClass(TypeName, ClassError))
		{
			const bool bIsSoft = LowerType.Contains(TEXT("soft"));
			const bool bIsClass = LowerType.StartsWith(TEXT("class")) || LowerType.Contains(TEXT("subclassof"));
			if (bIsClass)
			{
				AssignCategory(bIsSoft ? UEdGraphSchema_K2::PC_SoftClass : UEdGraphSchema_K2::PC_Class, Class);
			}
			else
			{
				AssignCategory(bIsSoft ? UEdGraphSchema_K2::PC_SoftObject : UEdGraphSchema_K2::PC_Object, Class);
			}
		}
		else
		{
			FString StructError;
			if (UScriptStruct* Struct = ResolveStruct(TypeName, StructError))
			{
				AssignCategory(UEdGraphSchema_K2::PC_Struct, Struct);
			}
			else
			{
				FString EnumError;
				if (UEnum* Enum = ResolveEnum(TypeName, EnumError))
				{
					// UE4 stores enum pins as byte pins whose subcategory object is the UEnum.
					AssignCategory(UEdGraphSchema_K2::PC_Byte, Enum);
				}
				else
				{
					OutError = FString::Printf(TEXT("Unknown pin type '%s'"), *TypeName);
					return false;
				}
			}
		}
	}

	if (OutPinType.ContainerType == EPinContainerType::Map && !ValueType.IsEmpty())
	{
		FEdGraphPinType Dummy;
		FString DummyError;
		if (!ParsePinType(ValueType, TEXT(""), TEXT(""), Dummy, DummyError))
		{
			OutError = DummyError.IsEmpty()
				? FString::Printf(TEXT("Unknown map value type '%s'"), *ValueType)
				: DummyError;
			return false;
		}
		OutPinType.PinValueType.TerminalCategory = Dummy.PinCategory;
		OutPinType.PinValueType.TerminalSubCategory = Dummy.PinSubCategory;
		OutPinType.PinValueType.TerminalSubCategoryObject = Dummy.PinSubCategoryObject;
	}

	return true;
}

FString FUnrealMCPUtils::PinTypeToString(const FEdGraphPinType& PinType)
{
	if (PinType.PinSubCategoryObject.IsValid())
	{
		return PinType.PinSubCategoryObject->GetPathName();
	}
	if (!PinType.PinSubCategory.IsNone())
	{
		return PinType.PinSubCategory.ToString();
	}
	return PinType.PinCategory.ToString();
}

FString FUnrealMCPUtils::TerminalTypeToString(const FEdGraphTerminalType& TerminalType)
{
	if (TerminalType.TerminalSubCategoryObject.IsValid())
	{
		return TerminalType.TerminalSubCategoryObject->GetPathName();
	}
	if (!TerminalType.TerminalSubCategory.IsNone())
	{
		return TerminalType.TerminalSubCategory.ToString();
	}
	return TerminalType.TerminalCategory.ToString();
}

FString FUnrealMCPUtils::ContainerTypeToString(const FEdGraphPinType& PinType)
{
	switch (PinType.ContainerType)
	{
	case EPinContainerType::Array: return TEXT("array");
	case EPinContainerType::Set: return TEXT("set");
	case EPinContainerType::Map: return TEXT("map");
	default: return TEXT("none");
	}
}

bool FUnrealMCPUtils::ResolveObjectPropertyPath(
	UObject* Root,
	const TArray<FString>& Segments,
	int32 MaxDepth,
	TArray<FObjectPathSegment>& OutSegments,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>* OutDetails)
{
	OutSegments.Reset();
	OutCode.Reset();
	OutError.Reset();
	if (!Root)
	{
		OutCode = TEXT("ObjectNotFound");
		OutError = TEXT("The root object is null");
		return false;
	}
	const int32 Limit = FMath::Clamp(MaxDepth, 1, 8);
	if (Segments.Num() > Limit)
	{
		OutCode = TEXT("TooDeep");
		OutError = FString::Printf(
			TEXT("property_path has %d segments; the limit is %d"), Segments.Num(), Limit);
		return false;
	}

	auto StandardName = [](const FString& Name)
	{
		return Name.IsEmpty() ? Name : FJsonObjectConverter::StandardizeCase(Name);
	};
	auto FindProperty = [&StandardName](UClass* Class, const FString& Segment) -> FProperty*
	{
		if (!Class)
		{
			return nullptr;
		}
		if (FProperty* Exact = Class->FindPropertyByName(FName(*Segment)))
		{
			return Exact;
		}
		const FString Standardized = StandardName(Segment);
		for (TFieldIterator<FProperty> It(Class); It; ++It)
		{
			if (Standardized.Equals(FJsonObjectConverter::StandardizeCase(It->GetName()), ESearchCase::IgnoreCase))
			{
				return *It;
			}
		}
		return nullptr;
	};

	UObject* Current = Root;
	TArray<FString> Prefix;
	for (int32 Index = 0; Index < Segments.Num(); ++Index)
	{
		const FString& Segment = Segments[Index];
		if (Segment.IsEmpty())
		{
			OutCode = TEXT("PathSegmentNotFound");
			OutError = FString::Printf(TEXT("property_path segment %d is empty"), Index);
			return false;
		}
		Prefix.Add(Segment);
		const FString PrefixText = FString::Join(Prefix, TEXT("."));

		if (AActor* Actor = Cast<AActor>(Current))
		{
			for (UActorComponent* Component : Actor->GetComponents())
			{
				if (Component && Component->GetName().Equals(Segment, ESearchCase::IgnoreCase))
				{
					FObjectPathSegment Row;
					Row.Segment = Segment;
					Row.Property = FString();
					Row.Class = Component->GetClass() ? Component->GetClass()->GetPathName() : FString();
					Row.ResolvedVia = TEXT("component");
					Row.Object = Component;
					OutSegments.Add(Row);
					Current = Component;
					break;
				}
			}
			if (Current != Actor)
			{
				continue;
			}
		}

		FProperty* Property = FindProperty(Current->GetClass(), Segment);
		if (!Property)
		{
			TArray<FString> Candidates;
			for (TFieldIterator<FProperty> It(Current->GetClass()); It; ++It)
			{
				if (CastField<FObjectPropertyBase>(*It) && IsEditableObjectProperty(*It))
				{
					Candidates.Add(StandardName(It->GetName()));
				}
			}
			if (AActor* Actor = Cast<AActor>(Current))
			{
				for (UActorComponent* Component : Actor->GetComponents())
				{
					if (Component)
					{
						Candidates.AddUnique(Component->GetName());
					}
				}
			}
			OutCode = TEXT("PathSegmentNotFound");
			OutError = FString::Printf(
				TEXT("'%s' is not an object property or component on '%s'"),
				*Segment,
				Current->GetClass() ? *Current->GetClass()->GetName() : TEXT("<null>"));
			if (OutDetails)
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetNumberField(TEXT("index"), Index);
				Details->SetStringField(TEXT("segment"), Segment);
				Details->SetStringField(TEXT("resolved_prefix"), PrefixText);
				Details->SetArrayField(
					TEXT("candidates"),
					[&Candidates]()
					{
						TArray<TSharedPtr<FJsonValue>> Values;
						for (const FString& Candidate : Candidates)
						{
							Values.Add(MakeShared<FJsonValueString>(Candidate));
						}
						return Values;
					}());
				*OutDetails = Details;
			}
			return false;
		}

		FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property);
		if (!ObjectProperty)
		{
			OutCode = TEXT("PathSegmentNotFound");
			OutError = FString::Printf(
				TEXT("'%s' is a %s, not an object reference; only object, weak, and soft references are supported"),
				*Segment,
				*Property->GetClass()->GetName());
			return false;
		}

		UObject* Next = ObjectProperty->GetObjectPropertyValue_InContainer(Current);
		FObjectPathSegment Row;
		Row.Segment = Segment;
		Row.Property = StandardName(Property->GetName());
		Row.Class = Next && Next->GetClass()
			? Next->GetClass()->GetPathName()
			: (ObjectProperty->PropertyClass ? ObjectProperty->PropertyClass->GetPathName() : FString());
		Row.ResolvedVia = TEXT("property");
		Row.Object = Next;
		OutSegments.Add(Row);
		if (!Next)
		{
			OutCode = TEXT("ObjectNotFound");
			OutError = FString::Printf(
				TEXT("'%s' resolved to a null object at '%s'"), *Segment, *PrefixText);
			return false;
		}
		Current = Next;
	}
	return true;
}

FUnrealMCPResult FUnrealMCPUtils::DescribeObjectPath(
	UObject* Root,
	const TArray<FString>& Segments,
	int32 MaxDepth,
	const FString& TargetKind,
	const FString& PropertyPath,
	const FString& Mode,
	const FString& Property,
	int32 MaxProperties,
	const TArray<TSharedPtr<FJsonValue>>* PropertyFields,
	int32 PropertyOffset,
	int32 PropertyLimit)
{
	TArray<FObjectPathSegment> Resolved;
	FString Code;
	FString Error;
	TSharedPtr<FJsonObject> Details;
	if (!ResolveObjectPropertyPath(Root, Segments, MaxDepth, Resolved, Code, Error, &Details))
	{
		return FUnrealMCPResult::Error(Code, Error, Details);
	}
	UObject* Final = Resolved.Num() > 0 ? Resolved.Last().Object : Root;

	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("target_kind"), TargetKind);
	Payload->SetStringField(TEXT("path"), PropertyPath);
	TArray<TSharedPtr<FJsonValue>> SegmentRows;
	for (const FObjectPathSegment& Segment : Resolved)
	{
		TSharedPtr<FJsonObject> Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("segment"), Segment.Segment);
		Row->SetStringField(TEXT("property"), Segment.Property);
		Row->SetStringField(TEXT("class"), Segment.Class);
		Row->SetStringField(TEXT("resolved_via"), Segment.ResolvedVia);
		SegmentRows.Add(MakeShared<FJsonValueObject>(Row));
	}
	Payload->SetArrayField(TEXT("segments"), SegmentRows);
	Payload->SetNumberField(TEXT("depth"), Resolved.Num());

	TSharedPtr<FJsonObject> ObjectJson = MakeShared<FJsonObject>();
	ObjectJson->SetStringField(TEXT("name"), Final ? Final->GetName() : FString());
	ObjectJson->SetStringField(
		TEXT("class"), Final && Final->GetClass() ? Final->GetClass()->GetName() : FString());
	ObjectJson->SetStringField(
		TEXT("class_path"), Final && Final->GetClass() ? Final->GetClass()->GetPathName() : FString());
	ObjectJson->SetStringField(TEXT("path"), Final ? Final->GetPathName() : FString());
	ObjectJson->SetStringField(
		TEXT("outer"), Final && Final->GetOuter() ? Final->GetOuter()->GetPathName() : FString());
	if (const AActor* Actor = Cast<AActor>(Final))
	{
		ObjectJson->SetStringField(TEXT("actor"), Actor->GetName());
	}
	else if (const UActorComponent* Component = Cast<UActorComponent>(Final))
	{
		ObjectJson->SetStringField(TEXT("component"), Component->GetName());
		ObjectJson->SetStringField(
			TEXT("actor"), Component->GetOwner() ? Component->GetOwner()->GetName() : FString());
	}
	Payload->SetObjectField(TEXT("object"), ObjectJson);

	if (Mode == TEXT("properties"))
	{
		TSharedPtr<FJsonObject> Properties;
		if (!EditableObjectToJson(Final, Properties, Error))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyReadFailed"), Error);
		}
		const int32 PageLimit = PropertyLimit >= 0
			? PropertyLimit
			: FMath::Clamp(MaxProperties, 1, 500);
		FUnrealMCPPropertyPage Page;
		FString PageCode;
		FString PageError;
		TSharedPtr<FJsonObject> PageDetails;
		if (!ProjectAndPageProperties(
				Properties,
				PropertyFields,
				PropertyOffset,
				PageLimit,
				Page,
				PageCode,
				PageError,
				PageDetails))
		{
			return FUnrealMCPResult::Error(PageCode, PageError, PageDetails);
		}
		Payload->SetObjectField(TEXT("properties"), Page.Page);
		Payload->SetNumberField(TEXT("properties_count"), Page.Count);
		Payload->SetNumberField(TEXT("properties_total"), Page.Total);
		Payload->SetNumberField(TEXT("property_offset"), Page.Offset);
		Payload->SetNumberField(TEXT("property_limit"), PageLimit);
		Payload->SetBoolField(TEXT("properties_truncated"), Page.bTruncated);
	}
	else if (Mode == TEXT("property"))
	{
		if (Property.IsEmpty())
		{
			return FUnrealMCPResult::Error(
				TEXT("InvalidRequest"), TEXT("property is required for mode=property"));
		}
		TSharedPtr<FJsonValue> Value;
		FString ReadCode;
		FString ReadError;
		TSharedPtr<FJsonObject> ReadDetails;
		if (HasPropertyPathSyntax(Property))
		{
			if (!ReadPropertyPathValue(Final, Property, 8, Value, ReadCode, ReadError, &ReadDetails))
			{
				return FUnrealMCPResult::Error(ReadCode, ReadError, ReadDetails);
			}
		}
		else if (!EditablePropertyToJson(Final, Property, Value, Error))
		{
			return FUnrealMCPResult::Error(TEXT("PropertyNotFound"), Error);
		}
		Payload->SetStringField(TEXT("property"), Property);
		Payload->SetField(TEXT("value"), Value);
	}
	else if (Mode != TEXT("object"))
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"), TEXT("mode must be object, properties, or property"));
	}
	return FUnrealMCPResult::Ok(Payload);
}

const TArray<FString>& FUnrealMCPUtils::ActorFieldNames()
{
	static const TArray<FString> Names = {
		TEXT("name"),
		TEXT("label"),
		TEXT("class"),
		TEXT("level"),
		TEXT("folder"),
		TEXT("parent"),
		TEXT("hidden"),
		TEXT("hidden_at_startup"),
		TEXT("location"),
		TEXT("rotation"),
		TEXT("scale"),
		TEXT("native_class"),
		TEXT("class_chain"),
		TEXT("tags"),
		TEXT("bounds"),
		TEXT("attach_socket"),
		TEXT("component_count"),
	};
	return Names;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::ActorToJson(
	const AActor* Actor,
	const FUnrealMCPJsonFieldSet* Fields,
	bool bIncludeEditorName)
{
	auto Include = [Fields, bIncludeEditorName](const TCHAR* Field)
	{
		if (FCString::Strcmp(Field, TEXT("editor_name")) == 0 && !bIncludeEditorName)
		{
			return false;
		}
		return !Fields || Fields->Matches(Field);
	};
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	const ULevel* Level = Actor ? Actor->GetLevel() : nullptr;
	const UPackage* Package = Level ? Level->GetOutermost() : nullptr;
	if (Include(TEXT("name")))
	{
		Json->SetStringField(TEXT("name"), Actor ? Actor->GetName() : FString());
	}
	if (Include(TEXT("editor_name")))
	{
		Json->SetStringField(
			TEXT("editor_name"), Actor ? UWorld::RemovePIEPrefix(Actor->GetName()) : FString());
	}
	if (Include(TEXT("label")))
	{
		Json->SetStringField(TEXT("label"), Actor ? Actor->GetActorLabel() : FString());
	}
	if (Include(TEXT("class")))
	{
		Json->SetStringField(
			TEXT("class"), Actor && Actor->GetClass() ? Actor->GetClass()->GetPathName() : FString());
	}
	if (Include(TEXT("level")))
	{
		Json->SetStringField(TEXT("level"), Package ? Package->GetName() : FString());
	}
	if (Include(TEXT("folder")))
	{
		Json->SetStringField(TEXT("folder"), Actor ? Actor->GetFolderPath().ToString() : FString());
	}
	if (Include(TEXT("parent")))
	{
		const AActor* ParentActor = Actor ? Actor->GetAttachParentActor() : nullptr;
		Json->SetStringField(TEXT("parent"), ParentActor ? ParentActor->GetName() : FString());
	}
	if (Include(TEXT("hidden")))
	{
		Json->SetBoolField(TEXT("hidden"), Actor && Actor->IsHiddenEd());
	}
	if (Include(TEXT("hidden_at_startup")))
	{
		Json->SetBoolField(TEXT("hidden_at_startup"), Actor && Actor->IsHiddenEdAtStartup());
	}
	if (Include(TEXT("location")))
	{
		Json->SetObjectField(
			TEXT("location"),
			FUnrealMCPUtils::VectorToJson(Actor ? Actor->GetActorLocation() : FVector::ZeroVector));
	}
	if (Include(TEXT("rotation")))
	{
		Json->SetObjectField(
			TEXT("rotation"),
			FUnrealMCPUtils::RotatorToJson(Actor ? Actor->GetActorRotation() : FRotator::ZeroRotator));
	}
	if (Include(TEXT("scale")))
	{
		Json->SetObjectField(
			TEXT("scale"),
			FUnrealMCPUtils::VectorToJson(Actor ? Actor->GetActorScale3D() : FVector::OneVector));
	}
	if (Include(TEXT("native_class")))
	{
		const UClass* NativeClass = Actor ? Actor->GetClass() : nullptr;
		while (NativeClass && NativeClass->ClassGeneratedBy)
		{
			NativeClass = NativeClass->GetSuperClass();
		}
		Json->SetStringField(
			TEXT("native_class"), NativeClass ? NativeClass->GetPathName() : FString());
	}
	if (Include(TEXT("class_chain")))
	{
		TArray<TSharedPtr<FJsonValue>> Chain;
		int32 Depth = 0;
		for (const UClass* Class = Actor ? Actor->GetClass() : nullptr;
			Class && Class != UObject::StaticClass() && Depth < 16;
			Class = Class->GetSuperClass(), ++Depth)
		{
			Chain.Add(MakeShared<FJsonValueString>(Class->GetPathName()));
		}
		Json->SetArrayField(TEXT("class_chain"), Chain);
	}
	if (Include(TEXT("tags")))
	{
		TArray<TSharedPtr<FJsonValue>> Tags;
		if (Actor)
		{
			Tags.Reserve(Actor->Tags.Num());
			for (const FName& Tag : Actor->Tags)
			{
				Tags.Add(MakeShared<FJsonValueString>(Tag.ToString()));
			}
		}
		Json->SetArrayField(TEXT("tags"), Tags);
	}
	if (Include(TEXT("bounds")))
	{
		FVector Origin = FVector::ZeroVector;
		FVector Extent = FVector::ZeroVector;
		if (Actor)
		{
			Actor->GetActorBounds(false, Origin, Extent, false);
		}
		TSharedPtr<FJsonObject> Bounds = MakeShared<FJsonObject>();
		Bounds->SetObjectField(TEXT("origin"), FUnrealMCPUtils::VectorToJson(Origin));
		Bounds->SetObjectField(TEXT("extent"), FUnrealMCPUtils::VectorToJson(Extent));
		Json->SetObjectField(TEXT("bounds"), Bounds);
	}
	if (Include(TEXT("attach_socket")))
	{
		const FName SocketName = Actor ? Actor->GetAttachParentSocketName() : NAME_None;
		Json->SetStringField(
			TEXT("attach_socket"), SocketName.IsNone() ? FString() : SocketName.ToString());
	}
	if (Include(TEXT("component_count")))
	{
		int32 ComponentCount = 0;
		if (Actor)
		{
			for (const UActorComponent* Component : Actor->GetComponents())
			{
				if (IsValid(Component))
				{
					++ComponentCount;
				}
			}
		}
		Json->SetNumberField(TEXT("component_count"), ComponentCount);
	}
	return Json;
}

bool FUnrealMCPUtils::ProjectAndPageProperties(
	const TSharedPtr<FJsonObject>& Source,
	const TArray<TSharedPtr<FJsonValue>>* FieldValues,
	int32 Offset,
	int32 Limit,
	FUnrealMCPPropertyPage& OutPage,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>& OutDetails)
{
	OutPage = FUnrealMCPPropertyPage();
	OutCode.Reset();
	OutError.Reset();
	OutDetails.Reset();
	if (!Source.IsValid())
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("properties are unavailable");
		return false;
	}
	TArray<FString> Keys;
	Source->Values.GetKeys(Keys);
	Keys.Sort();
	if (FieldValues)
	{
		if (FieldValues->Num() == 0)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("property_fields must be a non-empty array");
			OutDetails = MakeShared<FJsonObject>();
			OutDetails->SetStringField(TEXT("parameter"), TEXT("property_fields"));
			return false;
		}
		bool bAll = false;
		TSet<FString> Wanted;
		for (const TSharedPtr<FJsonValue>& Value : *FieldValues)
		{
			FString Field;
			if (!Value.IsValid() || !Value->TryGetString(Field) || Field.IsEmpty())
			{
				OutCode = TEXT("InvalidRequest");
				OutError = TEXT("property_fields entries must be strings");
				OutDetails = MakeShared<FJsonObject>();
				OutDetails->SetStringField(TEXT("parameter"), TEXT("property_fields"));
				return false;
			}
			if (Field == TEXT("*"))
			{
				bAll = true;
				continue;
			}
			Wanted.Add(Field);
		}
		if (!bAll)
		{
			TArray<FString> Unknown;
			for (const FString& Field : Wanted)
			{
				if (!Source->Values.Contains(Field))
				{
					Unknown.Add(Field);
				}
			}
			if (Unknown.Num() > 0)
			{
				OutCode = TEXT("UnknownParameter");
				OutError = FString::Printf(
					TEXT("Unknown property field '%s'"), *FString::Join(Unknown, TEXT(", ")));
				OutDetails = MakeShared<FJsonObject>();
				OutDetails->SetStringField(TEXT("parameter"), TEXT("property_fields"));
				OutDetails->SetStringField(TEXT("unknown"), FString::Join(Unknown, TEXT(", ")));
				TArray<TSharedPtr<FJsonValue>> Allowed;
				for (int32 AllowedIndex = 0; AllowedIndex < FMath::Min(20, Keys.Num()); ++AllowedIndex)
				{
					Allowed.Add(MakeShared<FJsonValueString>(Keys[AllowedIndex]));
				}
				OutDetails->SetArrayField(TEXT("allowed"), Allowed);
				return false;
			}
			Keys.RemoveAll(
				[&Wanted](const FString& Field)
				{
					return !Wanted.Contains(Field);
				});
		}
	}
	OutPage.Keys = Keys;
	OutPage.Total = Keys.Num();
	OutPage.Offset = FMath::Clamp(Offset, 0, OutPage.Total);
	OutPage.Limit = Limit;
	OutPage.Count = Limit <= 0
		? OutPage.Total - OutPage.Offset
		: FMath::Min(Limit, OutPage.Total - OutPage.Offset);
	OutPage.Page = MakeShared<FJsonObject>();
	for (int32 Index = OutPage.Offset; Index < OutPage.Offset + OutPage.Count; ++Index)
	{
		OutPage.Page->SetField(Keys[Index], Source->Values[Keys[Index]]);
	}
	OutPage.bTruncated = OutPage.Offset + OutPage.Count < OutPage.Total;
	return true;
}

bool FUnrealMCPUtils::ReadSpatialFilter(
	const TSharedPtr<FJsonObject>& Params,
	bool& bOutHasSpatial,
	FVector& OutNear,
	double& OutRadius,
	bool& bOutNearest,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>& OutDetails)
{
	bOutHasSpatial = false;
	bOutNearest = false;
	OutNear = FVector::ZeroVector;
	OutRadius = 0.0;
	OutCode.Reset();
	OutError.Reset();
	OutDetails.Reset();
	auto Fail = [&OutCode, &OutError, &OutDetails](
		const TCHAR* Code, const FString& Error, const TCHAR* Parameter)
	{
		OutCode = Code;
		OutError = Error;
		OutDetails = MakeShared<FJsonObject>();
		OutDetails->SetStringField(TEXT("parameter"), Parameter);
		return false;
	};
	const bool bHasNear = Params.IsValid() && Params->HasField(TEXT("near"));
	const bool bHasRadius = Params.IsValid() && Params->HasField(TEXT("radius"));
	bool bNearest = false;
	if (Params.IsValid() && Params->HasField(TEXT("nearest")))
	{
		if (!Params->TryGetBoolField(TEXT("nearest"), bNearest))
		{
			return Fail(TEXT("InvalidRequest"), TEXT("nearest must be a boolean"), TEXT("nearest"));
		}
	}
	if (!bHasNear)
	{
		if (bHasRadius)
		{
			return Fail(TEXT("InvalidRequest"), TEXT("radius requires near"), TEXT("radius"));
		}
		if (bNearest)
		{
			return Fail(TEXT("InvalidRequest"), TEXT("nearest requires near"), TEXT("nearest"));
		}
		return true;
	}
	if (!bHasRadius)
	{
		return Fail(TEXT("InvalidRequest"), TEXT("near requires radius"), TEXT("radius"));
	}
	const TSharedPtr<FJsonObject> NearObject = FUnrealMCPUtils::GetObjectParam(Params, TEXT("near"));
	if (!NearObject.IsValid())
	{
		return Fail(TEXT("InvalidRequest"), TEXT("near must be an object with x, y, and z"), TEXT("near"));
	}
	double X = 0.0;
	double Y = 0.0;
	double Z = 0.0;
	if (!NearObject->TryGetNumberField(TEXT("x"), X)
		|| !NearObject->TryGetNumberField(TEXT("y"), Y)
		|| !NearObject->TryGetNumberField(TEXT("z"), Z))
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("near requires numeric x, y, and z");
		OutDetails = MakeShared<FJsonObject>();
		OutDetails->SetStringField(TEXT("parameter"), TEXT("near"));
		TArray<TSharedPtr<FJsonValue>> Allowed;
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("x")));
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("y")));
		Allowed.Add(MakeShared<FJsonValueString>(TEXT("z")));
		OutDetails->SetArrayField(TEXT("allowed"), Allowed);
		return false;
	}
	if (!Params->TryGetNumberField(TEXT("radius"), OutRadius))
	{
		return Fail(TEXT("InvalidRequest"), TEXT("radius must be a number"), TEXT("radius"));
	}
	if (!FMath::IsFinite(OutRadius) || OutRadius <= 0.0)
	{
		return Fail(
			TEXT("InvalidRequest"),
			TEXT("radius must be a finite number greater than 0"),
			TEXT("radius"));
	}
	OutNear = FVector(X, Y, Z);
	bOutHasSpatial = true;
	bOutNearest = bNearest;
	return true;
}

bool FUnrealMCPUtils::WritePropertyPage(
	const TSharedPtr<FJsonObject>& Source,
	const TSharedPtr<FJsonObject>& Params,
	const TSharedPtr<FJsonObject>& Payload,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>& OutDetails)
{
	const TArray<TSharedPtr<FJsonValue>>* FieldValues = nullptr;
	if (Params.IsValid() && Params->HasField(TEXT("property_fields")))
	{
		if (!Params->TryGetArrayField(TEXT("property_fields"), FieldValues))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("property_fields must be a non-empty array");
			OutDetails = MakeShared<FJsonObject>();
			OutDetails->SetStringField(TEXT("parameter"), TEXT("property_fields"));
			return false;
		}
	}
	const int32 Offset = FUnrealMCPUtils::GetIntParam(Params, TEXT("property_offset"), 0);
	const int32 Limit = FUnrealMCPUtils::GetIntParam(Params, TEXT("property_limit"), 0);
	if (Offset < 0)
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("property_offset must be >= 0");
		OutDetails = MakeShared<FJsonObject>();
		OutDetails->SetStringField(TEXT("parameter"), TEXT("property_offset"));
		return false;
	}
	if (Limit < 0 || Limit > 5000)
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("property_limit must be from 0 to 5000");
		OutDetails = MakeShared<FJsonObject>();
		OutDetails->SetStringField(TEXT("parameter"), TEXT("property_limit"));
		OutDetails->SetNumberField(TEXT("min"), 0);
		OutDetails->SetNumberField(TEXT("max"), 5000);
		return false;
	}
	FUnrealMCPPropertyPage Page;
	if (!ProjectAndPageProperties(Source, FieldValues, Offset, Limit, Page, OutCode, OutError, OutDetails))
	{
		return false;
	}
	Payload->SetObjectField(TEXT("properties"), Page.Page);
	Payload->SetNumberField(TEXT("properties_count"), Page.Count);
	Payload->SetNumberField(TEXT("properties_total"), Page.Total);
	Payload->SetNumberField(TEXT("property_offset"), Page.Offset);
	Payload->SetNumberField(TEXT("property_limit"), Page.Limit);
	Payload->SetBoolField(TEXT("properties_truncated"), Page.bTruncated);
	return true;
}

namespace _Utils
{
	struct FPropertyPathSegment
	{
		FString Name;
		int32 Index = INDEX_NONE;
		bool bHasIndex = false;
	};

	bool ParsePropertyPath(
		const FString& Path, TArray<FPropertyPathSegment>& OutSegments, FString& OutError)
	{
		OutSegments.Reset();
		FString Trimmed = Path;
		Trimmed.TrimStartAndEndInline();
		if (Trimmed.IsEmpty())
		{
			OutError = TEXT("property must not be empty");
			return false;
		}
		TArray<FString> Parts;
		Trimmed.ParseIntoArray(Parts, TEXT("."), true);
		if (Parts.Num() == 0)
		{
			OutError = TEXT("property must not be empty");
			return false;
		}
		for (const FString& Part : Parts)
		{
			FPropertyPathSegment Segment;
			const int32 Open = Part.Find(TEXT("["));
			if (Open == INDEX_NONE)
			{
				Segment.Name = Part;
			}
			else
			{
				const int32 Close = Part.Find(TEXT("]"));
				if (Close == INDEX_NONE || Close != Part.Len() - 1 || Close < Open)
				{
					OutError = FString::Printf(TEXT("'%s' has an invalid array index"), *Part);
					return false;
				}
				Segment.Name = Part.Left(Open);
				const FString IndexText = Part.Mid(Open + 1, Close - Open - 1);
				if (IndexText.IsEmpty())
				{
					OutError = FString::Printf(TEXT("'%s' has an empty array index"), *Part);
					return false;
				}
				for (const TCHAR Ch : IndexText)
				{
					if (!FChar::IsDigit(Ch))
					{
						OutError = FString::Printf(
							TEXT("'%s' array index must be a non-negative integer"), *Part);
						return false;
					}
				}
				Segment.Index = FCString::Atoi(*IndexText);
				Segment.bHasIndex = true;
			}
			if (Segment.Name.IsEmpty()
				|| Segment.Name.Contains(TEXT("["))
				|| Segment.Name.Contains(TEXT("]")))
			{
				OutError = FString::Printf(TEXT("'%s' has an invalid property name"), *Part);
				return false;
			}
			OutSegments.Add(Segment);
		}
		return true;
	}

	TArray<FString> PropertyPathCandidates(const UStruct* Struct, const AActor* Actor)
	{
		TArray<FString> Candidates;
		if (Struct)
		{
			for (TFieldIterator<FProperty> It(Struct); It && Candidates.Num() < 20; ++It)
			{
				Candidates.Add(FJsonObjectConverter::StandardizeCase(It->GetName()));
			}
		}
		if (Actor)
		{
			for (const UActorComponent* Component : Actor->GetComponents())
			{
				if (Component && Candidates.Num() < 20)
				{
					Candidates.AddUnique(Component->GetName());
				}
			}
		}
		return Candidates;
	}

	bool PropertyPathError(
		const TCHAR* Code,
		const FString& Error,
		int32 Index,
		const FString& Segment,
		const TArray<FString>& Prefix,
		const TArray<FString>& Candidates,
		FString& OutCode,
		FString& OutError,
		TSharedPtr<FJsonObject>* OutDetails)
	{
		OutCode = Code;
		OutError = Error;
		if (OutDetails)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetNumberField(TEXT("index"), Index);
			Details->SetStringField(TEXT("segment"), Segment);
			Details->SetStringField(TEXT("resolved_prefix"), FString::Join(Prefix, TEXT(".")));
			Details->SetStringField(TEXT("parameter"), TEXT("property"));
			if (Candidates.Num() > 0)
			{
				TArray<TSharedPtr<FJsonValue>> Values;
				for (const FString& Candidate : Candidates)
				{
					Values.Add(MakeShared<FJsonValueString>(Candidate));
				}
				Details->SetArrayField(TEXT("candidates"), Values);
			}
			*OutDetails = Details;
		}
		return false;
	}
}

bool FUnrealMCPUtils::HasPropertyPathSyntax(const FString& Name)
{
	return Name.Contains(TEXT(".")) || Name.Contains(TEXT("["));
}

bool FUnrealMCPUtils::ResolvePropertyPath(
	UObject* Root,
	const FString& Path,
	int32 MaxDepth,
	FUnrealMCPResolvedPropertyPath& OutResolved,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>* OutDetails)
{
	OutResolved = FUnrealMCPResolvedPropertyPath();
	OutCode.Reset();
	OutError.Reset();
	if (OutDetails)
	{
		OutDetails->Reset();
	}
	if (!Root)
	{
		OutCode = TEXT("ObjectNotFound");
		OutError = TEXT("The root object is null");
		return false;
	}
	TArray<_Utils::FPropertyPathSegment> Segments;
	FString ParseError;
	if (!_Utils::ParsePropertyPath(Path, Segments, ParseError))
	{
		OutCode = TEXT("InvalidRequest");
		OutError = ParseError;
		if (OutDetails)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("property"));
			Details->SetStringField(TEXT("path"), Path);
			*OutDetails = Details;
		}
		return false;
	}
	const int32 Limit = FMath::Clamp(MaxDepth, 1, 8);
	if (Segments.Num() > Limit)
	{
		OutCode = TEXT("InvalidRequest");
		OutError = FString::Printf(
			TEXT("property has %d segments; the limit is %d"), Segments.Num(), Limit);
		if (OutDetails)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("property"));
			Details->SetNumberField(TEXT("max_depth"), Limit);
			Details->SetNumberField(TEXT("segments"), Segments.Num());
			*OutDetails = Details;
		}
		return false;
	}

	UObject* CurrentObject = Root;
	UScriptStruct* CurrentStruct = nullptr;
	void* CurrentData = nullptr;
	TArray<FString> Prefix;
	TArray<FString> Canonical;
	for (int32 Index = 0; Index < Segments.Num(); ++Index)
	{
		const _Utils::FPropertyPathSegment& Segment = Segments[Index];
		const bool bLast = Index == Segments.Num() - 1;
		Prefix.Add(Segment.Name);
		const FString SegmentText = Segment.bHasIndex
			? FString::Printf(TEXT("%s[%d]"), *Segment.Name, Segment.Index)
			: Segment.Name;

		if (CurrentObject)
		{
			if (const AActor* Actor = Cast<AActor>(CurrentObject))
			{
				if (!Segment.bHasIndex)
				{
					UActorComponent* Component = nullptr;
					for (UActorComponent* Candidate : Actor->GetComponents())
					{
						if (Candidate && Candidate->GetName().Equals(Segment.Name, ESearchCase::IgnoreCase))
						{
							Component = Candidate;
							break;
						}
					}
					if (Component)
					{
						if (bLast)
						{
							return _Utils::PropertyPathError(
								TEXT("PathSegmentNotFound"),
								FString::Printf(
									TEXT("'%s' is a component, not a property; use level_get_object to read components"),
									*Segment.Name),
								Index,
								Segment.Name,
								Prefix,
								_Utils::PropertyPathCandidates(Actor->GetClass(), Actor),
								OutCode,
								OutError,
								OutDetails);
						}
						CurrentObject = Component;
						CurrentStruct = nullptr;
						CurrentData = nullptr;
						Canonical.Add(Component->GetName());
						continue;
					}
				}
			}
		}

		const UStruct* ContainerType = CurrentObject
			? static_cast<const UStruct*>(CurrentObject->GetClass())
			: static_cast<const UStruct*>(CurrentStruct);
		FString FindError;
		FProperty* Property = ContainerType
			? _Utils::FindStructFieldForJsonKey(ContainerType, Segment.Name, FindError)
			: nullptr;
		if (!Property)
		{
			return _Utils::PropertyPathError(
				TEXT("PathSegmentNotFound"),
				FString::Printf(
					TEXT("'%s' was not found on %s"),
					*Segment.Name,
					ContainerType ? *ContainerType->GetName() : TEXT("<null>")),
				Index,
				Segment.Name,
				Prefix,
				_Utils::PropertyPathCandidates(ContainerType, Cast<AActor>(CurrentObject)),
				OutCode,
				OutError,
				OutDetails);
		}

		void* ContainerPtr = CurrentObject
			? static_cast<void*>(CurrentObject)
			: CurrentData;
		void* PropertyPtr = Property->ContainerPtrToValuePtr<void>(ContainerPtr);

		if (bLast)
		{
			if (Segment.bHasIndex)
			{
				FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
				if (!ArrayProperty)
				{
					return _Utils::PropertyPathError(
						TEXT("InvalidRequest"),
						FString::Printf(
							TEXT("'%s' is not an array; remove [%d]"), *Segment.Name, Segment.Index),
						Index,
						SegmentText,
						Prefix,
						{},
						OutCode,
						OutError,
						OutDetails);
				}
				FScriptArrayHelper Helper(ArrayProperty, PropertyPtr);
				if (!Helper.IsValidIndex(Segment.Index))
				{
					OutCode = TEXT("PathSegmentNotFound");
					OutError = FString::Printf(
						TEXT("index %d is outside '%s' (count %d)"),
						Segment.Index,
						*Segment.Name,
						Helper.Num());
					if (OutDetails)
					{
						TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
						Details->SetNumberField(TEXT("index"), Index);
						Details->SetStringField(TEXT("segment"), SegmentText);
						Details->SetNumberField(TEXT("array_count"), Helper.Num());
						Details->SetStringField(TEXT("parameter"), TEXT("property"));
						*OutDetails = Details;
					}
					return false;
				}
				FProperty* InnerProperty = ArrayProperty->Inner;
				void* ElementPtr = Helper.GetRawPtr(Segment.Index);
				OutResolved.Property = InnerProperty;
				OutResolved.ArrayOwnerProperty = ArrayProperty;
				OutResolved.ValuePtr = ElementPtr;
				OutResolved.ContainerObject = nullptr;
				OutResolved.ContainerStruct = nullptr;
				OutResolved.ContainerData = nullptr;
				if (FStructProperty* InnerStruct = CastField<FStructProperty>(InnerProperty))
				{
					OutResolved.ContainerStruct = InnerStruct->Struct;
					OutResolved.ContainerData = ElementPtr;
				}
			}
			else
			{
				OutResolved.Property = Property;
				OutResolved.ValuePtr = PropertyPtr;
				OutResolved.ContainerObject = CurrentObject;
				OutResolved.ContainerStruct = CurrentObject ? nullptr : CurrentStruct;
				OutResolved.ContainerData = CurrentObject ? nullptr : CurrentData;
			}
			OutResolved.Segments = Canonical;
			OutResolved.Segments.Add(SegmentText);
			OutResolved.CanonicalPath = FString::Join(OutResolved.Segments, TEXT("."));
			return true;
		}

		if (Segment.bHasIndex)
		{
			FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
			if (!ArrayProperty)
			{
				return _Utils::PropertyPathError(
					TEXT("InvalidRequest"),
					FString::Printf(
						TEXT("'%s' is not an array; remove [%d]"), *Segment.Name, Segment.Index),
					Index,
					SegmentText,
					Prefix,
					{},
					OutCode,
					OutError,
					OutDetails);
			}
			FScriptArrayHelper Helper(ArrayProperty, PropertyPtr);
			if (!Helper.IsValidIndex(Segment.Index))
			{
				OutCode = TEXT("PathSegmentNotFound");
				OutError = FString::Printf(
					TEXT("index %d is outside '%s' (count %d)"),
					Segment.Index,
					*Segment.Name,
					Helper.Num());
				if (OutDetails)
				{
					TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
					Details->SetNumberField(TEXT("index"), Index);
					Details->SetStringField(TEXT("segment"), SegmentText);
					Details->SetNumberField(TEXT("array_count"), Helper.Num());
					Details->SetStringField(TEXT("parameter"), TEXT("property"));
					*OutDetails = Details;
				}
				return false;
			}
			FProperty* InnerProperty = ArrayProperty->Inner;
			void* ElementPtr = Helper.GetRawPtr(Segment.Index);
			Canonical.Add(SegmentText);
			if (FStructProperty* InnerStruct = CastField<FStructProperty>(InnerProperty))
			{
				CurrentObject = nullptr;
				CurrentStruct = InnerStruct->Struct;
				CurrentData = ElementPtr;
				continue;
			}
			if (FObjectPropertyBase* InnerObject = CastField<FObjectPropertyBase>(InnerProperty))
			{
				UObject* Next = InnerObject->GetObjectPropertyValue(ElementPtr);
				if (!Next)
				{
					OutCode = TEXT("ObjectNotFound");
					OutError = FString::Printf(
						TEXT("'%s' resolved to a null object"), *SegmentText);
					return false;
				}
				CurrentObject = Next;
				CurrentStruct = nullptr;
				CurrentData = nullptr;
				continue;
			}
			return _Utils::PropertyPathError(
				TEXT("InvalidRequest"),
				FString::Printf(
					TEXT("array '%s' holds %s; only struct or object elements can be traversed"),
					*Segment.Name,
					*InnerProperty->GetClass()->GetName()),
				Index,
				SegmentText,
				Prefix,
				{},
				OutCode,
				OutError,
				OutDetails);
		}

		Canonical.Add(SegmentText);
		if (FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property))
		{
			UObject* Next = ObjectProperty->GetObjectPropertyValue(PropertyPtr);
			if (!Next)
			{
				OutCode = TEXT("ObjectNotFound");
				OutError = FString::Printf(
					TEXT("'%s' resolved to a null object"), *Segment.Name);
				return false;
			}
			CurrentObject = Next;
			CurrentStruct = nullptr;
			CurrentData = nullptr;
			continue;
		}
		if (FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			CurrentObject = nullptr;
			CurrentStruct = StructProperty->Struct;
			CurrentData = PropertyPtr;
			continue;
		}
		if (FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
		{
			return _Utils::PropertyPathError(
				TEXT("InvalidRequest"),
				FString::Printf(
					TEXT("array '%s' needs an element index, for example %s[0]"),
					*Segment.Name,
					*Segment.Name),
				Index,
				SegmentText,
				Prefix,
				{},
				OutCode,
				OutError,
				OutDetails);
		}
		return _Utils::PropertyPathError(
			TEXT("PathSegmentNotFound"),
			FString::Printf(
				TEXT("'%s' is a %s and cannot be traversed; only object, struct, and array properties are supported"),
				*Segment.Name,
				*Property->GetClass()->GetName()),
			Index,
			SegmentText,
			Prefix,
			_Utils::PropertyPathCandidates(ContainerType, nullptr),
			OutCode,
			OutError,
			OutDetails);
	}
	OutCode = TEXT("InvalidRequest");
	OutError = TEXT("property must have at least one segment");
	return false;
}

bool FUnrealMCPUtils::ReadPropertyPathValue(
	UObject* Root,
	const FString& Path,
	int32 MaxDepth,
	TSharedPtr<FJsonValue>& OutValue,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>* OutDetails)
{
	FUnrealMCPResolvedPropertyPath Resolved;
	if (!ResolvePropertyPath(Root, Path, MaxDepth, Resolved, OutCode, OutError, OutDetails))
	{
		return false;
	}
	const FProperty* GoverningProperty =
		Resolved.ArrayOwnerProperty ? Resolved.ArrayOwnerProperty : Resolved.Property;
	if (!_Utils::PropertyIsEditableData(GoverningProperty))
	{
		OutCode = TEXT("PropertyNotEditable");
		OutError = FString::Printf(TEXT("Property '%s' is not editable"), *Resolved.CanonicalPath);
		return false;
	}
	const int64 SkipFlags = CPF_Transient | CPF_Deprecated;
	OutValue = FJsonObjectConverter::UPropertyToJsonValue(
		Resolved.Property, Resolved.ValuePtr, CPF_Edit, SkipFlags);
	if (!OutValue.IsValid())
	{
		OutCode = TEXT("PropertyReadFailed");
		OutError = FString::Printf(TEXT("Failed to export property '%s'"), *Resolved.CanonicalPath);
		return false;
	}
	return true;
}

bool FUnrealMCPUtils::WritePropertyPathValue(
	UObject* Root,
	const FString& Path,
	const TSharedPtr<FJsonValue>& Value,
	int32 MaxDepth,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>* OutDetails,
	bool bValidateOnly)
{
	FUnrealMCPResolvedPropertyPath Resolved;
	if (!ResolvePropertyPath(Root, Path, MaxDepth, Resolved, OutCode, OutError, OutDetails))
	{
		return false;
	}
	FProperty* GoverningProperty =
		Resolved.ArrayOwnerProperty ? Resolved.ArrayOwnerProperty : Resolved.Property;
	if (!_Utils::PropertyIsEditableData(GoverningProperty)
		|| GoverningProperty->HasAnyPropertyFlags(CPF_EditConst))
	{
		OutCode = TEXT("PropertyNotEditable");
		OutError = FString::Printf(TEXT("Property '%s' is not editable"), *Resolved.CanonicalPath);
		return false;
	}
	if (!Value.IsValid())
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("value must not be null");
		return false;
	}
	TSharedPtr<FJsonObject> OneField = MakeShared<FJsonObject>();
	OneField->SetField(Resolved.Property->GetName(), Value);
	if (Resolved.ContainerObject)
	{
		FString WriteError;
		if (!PatchEditableObjectProperties(
				Resolved.ContainerObject, OneField, WriteError, nullptr, bValidateOnly))
		{
			OutCode = WriteError.Contains(TEXT("not editable"))
				? TEXT("PropertyNotEditable")
				: TEXT("InvalidRequest");
			OutError = WriteError;
			return false;
		}
		return true;
	}
	if (Resolved.ContainerStruct && Resolved.ContainerData)
	{
		UScriptStruct* Struct = Resolved.ContainerStruct;
		void* Temp = FMemory::Malloc(Struct->GetStructureSize(), Struct->GetMinAlignment());
		Struct->InitializeStruct(Temp);
		Struct->CopyScriptStruct(Temp, Resolved.ContainerData);
		FString WriteError;
		const bool bOk = ApplyJsonFieldsToStruct(OneField, Struct, Temp, WriteError);
		if (bOk && !bValidateOnly)
		{
			Struct->CopyScriptStruct(Resolved.ContainerData, Temp);
		}
		Struct->DestroyStruct(Temp);
		FMemory::Free(Temp);
		if (!bOk)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = WriteError;
			return false;
		}
		if (!bValidateOnly && Root)
		{
			FPropertyChangedEvent Event(Resolved.Property, EPropertyChangeType::ValueSet);
			Root->PostEditChangeProperty(Event);
		}
		return true;
	}
	if (!FJsonObjectConverter::JsonValueToUProperty(Value, Resolved.Property, Resolved.ValuePtr))
	{
		OutCode = TEXT("InvalidRequest");
		OutError = FString::Printf(
			TEXT("value could not be converted for '%s'"), *Resolved.CanonicalPath);
		return false;
	}
	if (!bValidateOnly && Root)
	{
		FPropertyChangedEvent Event(Resolved.Property, EPropertyChangeType::ValueSet);
		Root->PostEditChangeProperty(Event);
	}
	return true;
}

bool FUnrealMCPUtils::ApplyObjectPropertiesWithPaths(
	UObject* Target,
	const TSharedPtr<FJsonObject>& Values,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>* OutDetails,
	bool bValidateOnly)
{
	OutCode.Reset();
	OutError.Reset();
	if (OutDetails)
	{
		OutDetails->Reset();
	}
	if (!Target || !Values.IsValid())
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("Invalid object or values");
		return false;
	}
	TSharedPtr<FJsonObject> PlainValues = MakeShared<FJsonObject>();
	TArray<TPair<FString, TSharedPtr<FJsonValue>>> PathValues;
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Values->Values)
	{
		if (HasPropertyPathSyntax(Pair.Key))
		{
			PathValues.Add(TPair<FString, TSharedPtr<FJsonValue>>(Pair.Key, Pair.Value));
		}
		else
		{
			PlainValues->SetField(Pair.Key, Pair.Value);
		}
	}
	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : PathValues)
	{
		FString PathCode;
		FString PathError;
		TSharedPtr<FJsonObject> PathDetails;
		if (!WritePropertyPathValue(
				Target, Pair.Key, Pair.Value, 8, PathCode, PathError, &PathDetails, true))
		{
			OutCode = PathCode.IsEmpty() ? TEXT("InvalidRequest") : PathCode;
			OutError = PathError;
			if (OutDetails)
			{
				if (!PathDetails.IsValid())
				{
					PathDetails = MakeShared<FJsonObject>();
				}
				PathDetails->SetStringField(TEXT("field"), Pair.Key);
				*OutDetails = PathDetails;
			}
			return false;
		}
	}
	if (PlainValues->Values.Num() > 0)
	{
		if (!PatchEditableObjectProperties(Target, PlainValues, OutError, nullptr, bValidateOnly))
		{
			return false;
		}
	}
	if (bValidateOnly)
	{
		return true;
	}
	if (PathValues.Num() > 0)
	{
		PrepareTransactional(Target);
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : PathValues)
		{
			FString PathCode;
			FString PathError;
			TSharedPtr<FJsonObject> PathDetails;
			if (!WritePropertyPathValue(
					Target, Pair.Key, Pair.Value, 8, PathCode, PathError, &PathDetails, false))
			{
				OutCode = PathCode.IsEmpty() ? TEXT("InvalidRequest") : PathCode;
				OutError = PathError;
				if (OutDetails)
				{
					if (!PathDetails.IsValid())
					{
						PathDetails = MakeShared<FJsonObject>();
					}
					PathDetails->SetStringField(TEXT("field"), Pair.Key);
					*OutDetails = PathDetails;
				}
				return false;
			}
		}
	}
	return true;
}

bool FUnrealMCPUtils::ReadPropertyPageParams(
	const TSharedPtr<FJsonObject>& Params,
	const TArray<TSharedPtr<FJsonValue>>*& OutFields,
	int32& OutOffset,
	int32& OutLimit,
	FString& OutCode,
	FString& OutError,
	TSharedPtr<FJsonObject>& OutDetails)
{
	OutFields = nullptr;
	OutOffset = 0;
	OutLimit = -1;
	OutCode.Reset();
	OutError.Reset();
	if (OutDetails)
	{
		OutDetails.Reset();
	}
	if (Params.IsValid() && Params->HasField(TEXT("property_fields")))
	{
		if (!Params->TryGetArrayField(TEXT("property_fields"), OutFields))
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("property_fields must be a non-empty array");
			OutDetails = MakeShared<FJsonObject>();
			OutDetails->SetStringField(TEXT("parameter"), TEXT("property_fields"));
			return false;
		}
	}
	OutOffset = FUnrealMCPUtils::GetIntParam(Params, TEXT("property_offset"), 0);
	if (OutOffset < 0)
	{
		OutCode = TEXT("InvalidRequest");
		OutError = TEXT("property_offset must be >= 0");
		OutDetails = MakeShared<FJsonObject>();
		OutDetails->SetStringField(TEXT("parameter"), TEXT("property_offset"));
		OutDetails->SetNumberField(TEXT("min"), 0);
		return false;
	}
	if (Params.IsValid() && Params->HasField(TEXT("property_limit")))
	{
		OutLimit = FUnrealMCPUtils::GetIntParam(Params, TEXT("property_limit"), 0);
		if (OutLimit < 0 || OutLimit > 5000)
		{
			OutCode = TEXT("InvalidRequest");
			OutError = TEXT("property_limit must be from 0 to 5000");
			OutDetails = MakeShared<FJsonObject>();
			OutDetails->SetStringField(TEXT("parameter"), TEXT("property_limit"));
			OutDetails->SetNumberField(TEXT("min"), 0);
			OutDetails->SetNumberField(TEXT("max"), 5000);
			return false;
		}
	}
	return true;
}
