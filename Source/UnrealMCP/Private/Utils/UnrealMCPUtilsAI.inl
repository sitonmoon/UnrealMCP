// Included by UnrealMCPUtils.cpp. Not a standalone translation unit.

namespace _Utils
{
	struct FUnrealMCPBlackboardKeyTypeAlias
	{
		const TCHAR* Alias;
		const TCHAR* ClassPath;
	};

	const FUnrealMCPBlackboardKeyTypeAlias* Utils_FindBlackboardKeyTypeAlias(const FString& InName)
	{
		static const FUnrealMCPBlackboardKeyTypeAlias Aliases[] = {
			{TEXT("bool"), TEXT("/Script/AIModule.BlackboardKeyType_Bool")},
			{TEXT("int"), TEXT("/Script/AIModule.BlackboardKeyType_Int")},
			{TEXT("float"), TEXT("/Script/AIModule.BlackboardKeyType_Float")},
			{TEXT("string"), TEXT("/Script/AIModule.BlackboardKeyType_String")},
			{TEXT("name"), TEXT("/Script/AIModule.BlackboardKeyType_Name")},
			{TEXT("vector"), TEXT("/Script/AIModule.BlackboardKeyType_Vector")},
			{TEXT("rotator"), TEXT("/Script/AIModule.BlackboardKeyType_Rotator")},
			{TEXT("object"), TEXT("/Script/AIModule.BlackboardKeyType_Object")},
			{TEXT("class"), TEXT("/Script/AIModule.BlackboardKeyType_Class")},
			{TEXT("enum"), TEXT("/Script/AIModule.BlackboardKeyType_Enum")},
			{TEXT("native_enum"), TEXT("/Script/AIModule.BlackboardKeyType_NativeEnum")},
		};
		static const TCHAR* Synonyms[][2] = {
			{TEXT("boolean"), TEXT("bool")},
			{TEXT("integer"), TEXT("int")},
			{TEXT("number"), TEXT("float")},
			{TEXT("str"), TEXT("string")},
			{TEXT("nativeenum"), TEXT("native_enum")},
			{TEXT("cppenum"), TEXT("native_enum")},
			{TEXT("cxx_enum"), TEXT("native_enum")},
		};

		FString Lower = InName.TrimStartAndEnd().ToLower();
		for (const TCHAR* const* Pair : Synonyms)
		{
			if (Lower == Pair[0])
			{
				Lower = Pair[1];
				break;
			}
		}
		for (const FUnrealMCPBlackboardKeyTypeAlias& Alias : Aliases)
		{
			if (Lower == Alias.Alias)
			{
				return &Alias;
			}
		}
		return nullptr;
	}

	FString Utils_BlackboardKeyTypeAliasForClass(const UClass* KeyClass)
	{
		if (!KeyClass)
		{
			return FString();
		}
		const FString ShortName = KeyClass->GetName();
		if (ShortName.StartsWith(TEXT("BlackboardKeyType_")))
		{
			const FString Suffix = ShortName.RightChop(FCString::Strlen(TEXT("BlackboardKeyType_")));
			return Suffix == TEXT("NativeEnum") ? FString(TEXT("native_enum")) : Suffix.ToLower();
		}
		return ShortName;
	}

	UClass* Utils_ReadClassProperty(UObject* Object, const FName& PropertyName)
	{
		if (!Object)
		{
			return nullptr;
		}
		FProperty* Property = Object->GetClass()->FindPropertyByName(PropertyName);
		if (FClassProperty* ClassProperty = CastField<FClassProperty>(Property))
		{
			return *ClassProperty->ContainerPtrToValuePtr<UClass*>(Object);
		}
		if (FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
		{
			return Cast<UClass>(ObjectProperty->GetObjectPropertyValue_InContainer(Object));
		}
		return nullptr;
	}

	UEnum* Utils_ReadEnumProperty(UObject* Object, const FName& PropertyName)
	{
		if (!Object)
		{
			return nullptr;
		}
		FObjectProperty* Property = CastField<FObjectProperty>(Object->GetClass()->FindPropertyByName(PropertyName));
		return Property ? Cast<UEnum>(Property->GetObjectPropertyValue_InContainer(Object)) : nullptr;
	}

	FString Utils_ReadStringProperty(const UObject* Object, const FName& PropertyName)
	{
		if (!Object)
		{
			return FString();
		}
		FProperty* Property = Object->GetClass()->FindPropertyByName(PropertyName);
		if (FStrProperty* StringProperty = CastField<FStrProperty>(Property))
		{
			return StringProperty->GetPropertyValue_InContainer(Object);
		}
		if (FNameProperty* NameProperty = CastField<FNameProperty>(Property))
		{
			return NameProperty->GetPropertyValue_InContainer(Object).ToString();
		}
		return FString();
	}
}

const TArray<FString>& FUnrealMCPUtils::BlackboardKeyTypeNames()
{
	static const TArray<FString> Names = {
		TEXT("bool"),
		TEXT("int"),
		TEXT("float"),
		TEXT("string"),
		TEXT("name"),
		TEXT("vector"),
		TEXT("rotator"),
		TEXT("object"),
		TEXT("class"),
		TEXT("enum"),
		TEXT("native_enum"),
	};
	return Names;
}

UClass* FUnrealMCPUtils::ResolveBlackboardKeyTypeClass(const FString& InName, FString& OutError)
{
	const FString Trimmed = InName.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		OutError = TEXT("key_type is required");
		return nullptr;
	}

	FString ClassPath = Trimmed;
	if (const _Utils::FUnrealMCPBlackboardKeyTypeAlias* Alias = _Utils::Utils_FindBlackboardKeyTypeAlias(Trimmed))
	{
		ClassPath = Alias->ClassPath;
	}

	FString ResolveError;
	UClass* KeyClass = ResolveClass(ClassPath, ResolveError);
	if (!KeyClass)
	{
		OutError = FString::Printf(TEXT("Unknown blackboard key type '%s'"), *Trimmed);
		return nullptr;
	}
	if (!KeyClass->IsChildOf(UBlackboardKeyType::StaticClass()))
	{
		OutError = FString::Printf(TEXT("Class '%s' is not a UBlackboardKeyType"), *Trimmed);
		return nullptr;
	}
	if (KeyClass->HasAnyClassFlags(CLASS_Abstract))
	{
		OutError = FString::Printf(TEXT("Blackboard key type '%s' is abstract"), *Trimmed);
		return nullptr;
	}
	return KeyClass;
}

TSharedPtr<FJsonObject> FUnrealMCPUtils::DescribeBlackboardKeyType(const UBlackboardKeyType* KeyType)
{
	TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
	if (!KeyType)
	{
		return Json;
	}
	UBlackboardKeyType* MutableKeyType = const_cast<UBlackboardKeyType*>(KeyType);
	const UClass* KeyClass = KeyType->GetClass();
	Json->SetStringField(TEXT("type"), _Utils::Utils_BlackboardKeyTypeAliasForClass(KeyClass));
	Json->SetStringField(TEXT("class"), KeyClass->GetPathName());
	Json->SetStringField(TEXT("display_name"), KeyClass->GetDisplayNameText().ToString());

	if (UClass* BaseClass = _Utils::Utils_ReadClassProperty(MutableKeyType, TEXT("BaseClass")))
	{
		Json->SetStringField(TEXT("base_class"), BaseClass->GetPathName());
	}
	const FString EnumName = _Utils::Utils_ReadStringProperty(KeyType, TEXT("EnumName"));
	if (!EnumName.IsEmpty())
	{
		Json->SetStringField(TEXT("enum_name"), EnumName);
	}
	if (UEnum* EnumAsset = _Utils::Utils_ReadEnumProperty(MutableKeyType, TEXT("EnumType")))
	{
		Json->SetStringField(TEXT("enum_asset"), EnumAsset->GetPathName());
	}
	return Json;
}

UEdGraphNode* FUnrealMCPUtils::ResolveGraphNodeByGuidPrefix(
	UEdGraph* Graph,
	const FString& GuidText,
	TArray<UEdGraphNode*>& OutCandidates,
	FString& OutError)
{
	if (!Graph)
	{
		OutCandidates.Reset();
		OutError = TEXT("Graph not found");
		return nullptr;
	}
	return ResolveGraphNodeByGuidPrefix(Graph->Nodes, GuidText, OutCandidates, OutError);
}

UEdGraphNode* FUnrealMCPUtils::ResolveGraphNodeByGuidPrefix(
	const TArray<UEdGraphNode*>& Nodes,
	const FString& GuidText,
	TArray<UEdGraphNode*>& OutCandidates,
	FString& OutError)
{
	OutCandidates.Reset();
	const FString Trimmed = GuidText.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		OutError = TEXT("guid is required");
		return nullptr;
	}
	FGuid Guid;
	if (FGuid::Parse(Trimmed, Guid))
	{
		for (UEdGraphNode* Node : Nodes)
		{
			if (Node && Node->NodeGuid == Guid)
			{
				return Node;
			}
		}
		OutError = FString::Printf(TEXT("Node '%s' not found"), *Trimmed);
		return nullptr;
	}
	const FString Prefix = Trimmed.ToUpper();
	for (UEdGraphNode* Node : Nodes)
	{
		if (Node && Node->NodeGuid.ToString().ToUpper().StartsWith(Prefix))
		{
			OutCandidates.Add(Node);
		}
	}
	if (OutCandidates.Num() == 1)
	{
		return OutCandidates[0];
	}
	if (OutCandidates.Num() > 1)
	{
		OutError = FString::Printf(TEXT("guid prefix '%s' matches %d nodes"), *Trimmed, OutCandidates.Num());
		return nullptr;
	}
	OutError = FString::Printf(TEXT("Node '%s' not found"), *Trimmed);
	return nullptr;
}
