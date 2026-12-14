#include "Handlers/Blueprints/UnrealMCPWidgetHandler.h"

#include "Animation/MovieScene2DTransformSection.h"
#include "Animation/MovieScene2DTransformTrack.h"
#include "Animation/MovieSceneMarginSection.h"
#include "Animation/MovieSceneMarginTrack.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Misc/EnumClassFlags.h"
#include "Channels/MovieSceneFloatChannel.h"
#include "Curves/RichCurve.h"
#include "Channels/MovieSceneIntegerChannel.h"
#include "Channels/MovieSceneObjectPathChannel.h"
#include "Channels/MovieSceneStringChannel.h"
#include "Components/PanelSlot.h"
#include "Components/Widget.h"
#include "K2Node_WidgetAnimationEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/Kismet2NameValidators.h"
#include "Materials/MaterialInterface.h"
#include "ScopedTransaction.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieSceneByteSection.h"
#include "Sections/MovieSceneColorSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Sections/MovieSceneIntegerSection.h"
#include "Sections/MovieSceneObjectPropertySection.h"
#include "Sections/MovieSceneParameterSection.h"
#include "Sections/MovieSceneStringSection.h"
#include "Sections/MovieSceneVectorSection.h"
#include "Slate/WidgetTransform.h"
#include "Styling/SlateColor.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneByteTrack.h"
#include "Tracks/MovieSceneColorTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieSceneIntegerTrack.h"
#include "Tracks/MovieSceneObjectPropertyTrack.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "Tracks/MovieSceneStringTrack.h"
#include "Tracks/MovieSceneVectorTrack.h"
#include "Animation/MovieSceneWidgetMaterialTrack.h"
#include "Animation/WidgetMaterialTrackUtilities.h"
#include "UObject/EnumProperty.h"
#include "Layout/Margin.h"
#include "MovieScene.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "Utils/UnrealMCPUtils.h"
#include "Handlers/Blueprints/UnrealMCPWidgetAnimationShared.h"

namespace _WidgetHandler
{
	FUnrealMCPStatus ApplyPlaybackRange(UMovieScene* MovieScene, double Start, double End){
		const FUnrealMCPStatus Valid = FUnrealMCPUtils::ValidateInclusiveRange(MovieScene, Start, End);
		if (!Valid.bOk)
		{
			return Valid;
		}

		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		FUnrealMCPUtils::SetInclusivePlaybackRange(MovieScene, Start, End);
		return FUnrealMCPStatus::Ok();
	}

	bool HasFunctionNamed(const UWidgetBlueprint* WidgetBlueprint, const FString& Name){
		const FName FunctionName(*Name);
		const UClass* SkeletonClass = WidgetBlueprint->SkeletonGeneratedClass;
		const UClass* GeneratedClass = WidgetBlueprint->GeneratedClass;
		return (SkeletonClass && SkeletonClass->FindFunctionByName(FunctionName))
			|| (GeneratedClass && GeneratedClass->FindFunctionByName(FunctionName));
	}

	FUnrealMCPStatus ValidateAnimationName(UWidgetBlueprint* WidgetBlueprint, const FString& Name, const UWidgetAnimation* Current){
		if (Name.IsEmpty())
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("animation name is required"));
		}
		if (!FName::IsValidXName(Name, INVALID_OBJECTNAME_CHARACTERS))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("Animation name '%s' contains invalid characters"), *Name));
		}

		if (UWidgetAnimation* Existing = FindObject<UWidgetAnimation>(WidgetBlueprint, *Name, true))
		{
			if (Existing != Current)
			{
				return FUnrealMCPStatus::Fail(TEXT("NameConflict"), FString::Printf(TEXT("An animation named '%s' already exists"), *Name));
			}
		}
		if (WidgetBlueprint->WidgetTree && WidgetBlueprint->WidgetTree->FindWidget(*Name))
		{
			return FUnrealMCPStatus::Fail(TEXT("NameConflict"), FString::Printf(TEXT("A widget named '%s' already exists"), *Name));
		}
		if (HasFunctionNamed(WidgetBlueprint, Name))
		{
			return FUnrealMCPStatus::Fail(TEXT("NameConflict"), FString::Printf(TEXT("A function named '%s' already exists"), *Name));
		}

		if (WidgetBlueprint->ParentClass)
		{
			if (FProperty* Property = WidgetBlueprint->ParentClass->FindPropertyByName(*Name))
			{
				if (Property->HasMetaData(TEXT("BindWidgetAnim")))
				{
					return FUnrealMCPStatus::Ok();
				}
			}
		}

		FKismetNameValidator Validator(WidgetBlueprint, Current ? Current->GetFName() : NAME_None);
		const EValidatorResult Result = Validator.IsValid(Name);
		if (Result != EValidatorResult::Ok)
		{
			return FUnrealMCPStatus::Fail(TEXT("NameConflict"), INameValidatorInterface::GetErrorText(Name, Result).ToString());
		}
		return FUnrealMCPStatus::Ok();
	}

	FString MakeUniqueAnimationName(UWidgetBlueprint* WidgetBlueprint){
		const FString BaseName = TEXT("NewAnimation");
		FString Candidate = BaseName;
		for (int32 Index = 1; Index < 10000; ++Index)
		{
			if (ValidateAnimationName(WidgetBlueprint, Candidate, nullptr).bOk)
			{
				return Candidate;
			}
			Candidate = FString::Printf(TEXT("%s_%d"), *BaseName, Index);
		}
		return FString();
	}

	const TCHAR* TrackKindName(TrackKind Kind){
		switch (Kind)
		{
		case TrackKind::Float: return TEXT("float");
		case TrackKind::Bool: return TEXT("bool");
		case TrackKind::Byte: return TEXT("byte");
		case TrackKind::Color: return TEXT("color");
		case TrackKind::Transform: return TEXT("transform");
		case TrackKind::Margin: return TEXT("margin");
		case TrackKind::Vector: return TEXT("vector");
		case TrackKind::Integer: return TEXT("integer");
		case TrackKind::String: return TEXT("string");
		case TrackKind::Object: return TEXT("object");
		case TrackKind::Transform3D: return TEXT("transform3d");
		default: return TEXT("other");
		}
	}

	TrackKind KindFromTrack(const UMovieSceneTrack* Track){
		if (!Track)
		{
			return TrackKind::Other;
		}
		if (Track->IsA<UMovieSceneFloatTrack>()) return TrackKind::Float;
		if (Track->IsA<UMovieSceneBoolTrack>()) return TrackKind::Bool;
		if (Track->IsA<UMovieSceneByteTrack>()) return TrackKind::Byte;
		if (Track->IsA<UMovieSceneColorTrack>()) return TrackKind::Color;
		if (Track->IsA<UMovieScene2DTransformTrack>()) return TrackKind::Transform;
		if (Track->IsA<UMovieSceneMarginTrack>()) return TrackKind::Margin;
		if (Track->IsA<UMovieSceneVectorTrack>()) return TrackKind::Vector;
		if (Track->IsA<UMovieSceneIntegerTrack>()) return TrackKind::Integer;
		if (Track->IsA<UMovieSceneStringTrack>()) return TrackKind::String;
		if (Track->IsA<UMovieSceneObjectPropertyTrack>()) return TrackKind::Object;
		if (Track->IsA<UMovieScene3DTransformTrack>()) return TrackKind::Transform3D;
		return TrackKind::Other;
	}

	TrackType TypeFromProperty(FProperty* Property, FString& OutError){
		TrackType Type;
		if (!Property)
		{
			OutError = TEXT("property was not found");
			return Type;
		}
		if (CastField<FFloatProperty>(Property))
		{
			Type.Kind = TrackKind::Float;
			Type.TrackClass = UMovieSceneFloatTrack::StaticClass();
			return Type;
		}
		if (CastField<FBoolProperty>(Property))
		{
			Type.Kind = TrackKind::Bool;
			Type.TrackClass = UMovieSceneBoolTrack::StaticClass();
			return Type;
		}
		if (FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
		{
			Type.Kind = TrackKind::Byte;
			Type.TrackClass = UMovieSceneByteTrack::StaticClass();
			Type.Enum = ByteProperty->Enum;
			return Type;
		}
		if (FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			if (!CastField<FByteProperty>(EnumProperty->GetUnderlyingProperty()))
			{
				OutError = FString::Printf(TEXT("Property '%s' is an enum wider than a byte"), *Property->GetName());
				return Type;
			}
			Type.Kind = TrackKind::Byte;
			Type.TrackClass = UMovieSceneByteTrack::StaticClass();
			Type.Enum = EnumProperty->GetEnum();
			return Type;
		}
		if (FStructProperty* StructProperty = CastField<FStructProperty>(Property))
		{
			if (StructProperty->Struct == TBaseStructure<FLinearColor>::Get() || StructProperty->Struct == FSlateColor::StaticStruct())
			{
				Type.Kind = TrackKind::Color;
				Type.TrackClass = UMovieSceneColorTrack::StaticClass();
				return Type;
			}
			if (StructProperty->Struct == FWidgetTransform::StaticStruct())
			{
				Type.Kind = TrackKind::Transform;
				Type.TrackClass = UMovieScene2DTransformTrack::StaticClass();
				return Type;
			}
			if (StructProperty->Struct == TBaseStructure<FMargin>::Get())
			{
				Type.Kind = TrackKind::Margin;
				Type.TrackClass = UMovieSceneMarginTrack::StaticClass();
				return Type;
			}
			if (StructProperty->Struct == TBaseStructure<FVector2D>::Get())
			{
				Type.Kind = TrackKind::Vector;
				Type.TrackClass = UMovieSceneVectorTrack::StaticClass();
				Type.Channels = 2;
				return Type;
			}
			if (StructProperty->Struct == TBaseStructure<FVector>::Get())
			{
				Type.Kind = TrackKind::Vector;
				Type.TrackClass = UMovieSceneVectorTrack::StaticClass();
				Type.Channels = 3;
				return Type;
			}
			if (StructProperty->Struct == TBaseStructure<FVector4>::Get())
			{
				Type.Kind = TrackKind::Vector;
				Type.TrackClass = UMovieSceneVectorTrack::StaticClass();
				Type.Channels = 4;
				return Type;
			}
			if (StructProperty->Struct == TBaseStructure<FTransform>::Get())
			{
				Type.Kind = TrackKind::Transform3D;
				Type.TrackClass = UMovieScene3DTransformTrack::StaticClass();
				return Type;
			}
		}
		if (CastField<FIntProperty>(Property))
		{
			Type.Kind = TrackKind::Integer;
			Type.TrackClass = UMovieSceneIntegerTrack::StaticClass();
			return Type;
		}
		if (CastField<FStrProperty>(Property))
		{
			Type.Kind = TrackKind::String;
			Type.TrackClass = UMovieSceneStringTrack::StaticClass();
			return Type;
		}
		if (FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Property))
		{
			if (!ObjectProperty->IsA<FClassProperty>() && ObjectProperty->PropertyClass)
			{
				Type.Kind = TrackKind::Object;
				Type.TrackClass = UMovieSceneObjectPropertyTrack::StaticClass();
				Type.PropertyClass = ObjectProperty->PropertyClass;
				return Type;
			}
		}
		if (CastField<FTextProperty>(Property))
		{
			OutError = FString::Printf(TEXT("Property '%s' is FText and cannot be animated"), *Property->GetName());
			return Type;
		}

		OutError = FString::Printf(TEXT("Property '%s' cannot be animated"), *Property->GetName());
		return Type;
	}

	int32 CountTracks(const UWidgetAnimation* Animation){
		const UMovieScene* MovieScene = Animation ? Animation->GetMovieScene() : nullptr;
		if (!MovieScene)
		{
			return 0;
		}

		int32 Count = MovieScene->GetMasterTracks().Num();
		TSet<FGuid> Guids;
		for (const FWidgetAnimationBinding& Binding : Animation->AnimationBindings)
		{
			Guids.Add(Binding.AnimationGuid);
		}
		for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
		{
			if (Guids.Contains(Binding.GetObjectGuid()))
			{
				Count += Binding.GetTracks().Num();
			}
		}
		return Count;
	}

	TSharedPtr<FJsonObject> AnimationToJson(const UWidgetAnimation* Animation){
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("name"), Animation->GetName());
		Json->SetStringField(TEXT("display_name"), Animation->GetDisplayLabel());
		double Start = 0.0;
		double End = 0.0;
		if (const UMovieScene* MovieScene = Animation->GetMovieScene())
		{
			FUnrealMCPUtils::ReadPlaybackRange(MovieScene, Start, End);
			Json->SetNumberField(TEXT("fps"), MovieScene->GetDisplayRate().AsDecimal());
		}
		else
		{
			Json->SetNumberField(TEXT("fps"), 20.0);
		}
		Json->SetNumberField(TEXT("start"), Start);
		Json->SetNumberField(TEXT("end"), End);
		Json->SetNumberField(TEXT("binding_count"), Animation->AnimationBindings.Num());
		Json->SetNumberField(TEXT("track_count"), CountTracks(Animation));
		return Json;
	}

	const FWidgetAnimationBinding* FindAnimationBinding(const UWidgetAnimation* Animation, const UWidget* Widget, bool bSlot){
		const FName WidgetName = Widget->GetFName();
		const FName SlotName = bSlot && Widget->Slot ? Widget->Slot->GetFName() : NAME_None;
		for (const FWidgetAnimationBinding& Binding : Animation->AnimationBindings)
		{
			if (Binding.WidgetName != WidgetName)
			{
				continue;
			}
			if (bSlot)
			{
				if (Binding.SlotWidgetName == SlotName)
				{
					return &Binding;
				}
			}
			else if (Binding.SlotWidgetName.IsNone())
			{
				return &Binding;
			}
		}
		return nullptr;
	}

	FGuid EnsurePossessable(UWidgetBlueprint* WidgetBlueprint, UWidgetAnimation* Animation, UWidget* Widget, bool bSlot){
		UMovieScene* MovieScene = Animation->GetMovieScene();
		UObject* Possessed = bSlot ? static_cast<UObject*>(Widget->Slot) : static_cast<UObject*>(Widget);
		const FName WidgetName = Widget->GetFName();
		const FName SlotName = bSlot ? Widget->Slot->GetFName() : NAME_None;
		for (const FWidgetAnimationBinding& Binding : Animation->AnimationBindings)
		{
			const bool bWidgetMatch = Binding.WidgetName == WidgetName;
			const bool bSlotMatch = bSlot ? Binding.SlotWidgetName == SlotName : Binding.SlotWidgetName.IsNone();
			if (bWidgetMatch && bSlotMatch && MovieScene->FindPossessable(Binding.AnimationGuid))
			{
				return Binding.AnimationGuid;
			}
		}

		FUnrealMCPUtils::PrepareTransactional(Animation);
		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		const FGuid Guid = MovieScene->AddPossessable(Possessed->GetName(), Possessed->GetClass());
		int32 ExistingIndex = INDEX_NONE;
		for (int32 Index = 0; Index < Animation->AnimationBindings.Num(); ++Index)
		{
			const FWidgetAnimationBinding& Binding = Animation->AnimationBindings[Index];
			const bool bWidgetMatch = Binding.WidgetName == WidgetName;
			const bool bSlotMatch = bSlot ? Binding.SlotWidgetName == SlotName : Binding.SlotWidgetName.IsNone();
			if (bWidgetMatch && bSlotMatch)
			{
				ExistingIndex = Index;
				break;
			}
		}

		if (ExistingIndex == INDEX_NONE)
		{
			FWidgetAnimationBinding Binding;
			Binding.AnimationGuid = Guid;
			Binding.WidgetName = WidgetName;
			Binding.SlotWidgetName = SlotName;
			Binding.bIsRootWidget = !bSlot && WidgetBlueprint->WidgetTree && WidgetBlueprint->WidgetTree->RootWidget == Widget;
			Animation->AnimationBindings.Add(Binding);
		}
		else
		{
			Animation->AnimationBindings[ExistingIndex].AnimationGuid = Guid;
			Animation->AnimationBindings[ExistingIndex].SlotWidgetName = SlotName;
			Animation->AnimationBindings[ExistingIndex].bIsRootWidget = !bSlot && WidgetBlueprint->WidgetTree && WidgetBlueprint->WidgetTree->RootWidget == Widget;
		}
		return Guid;
	}

	UMovieScenePropertyTrack* FindPropertyTrack(UMovieScene* MovieScene, const FGuid& Guid, FName PropertyName){
		FMovieSceneBinding* Binding = MovieScene->FindBinding(Guid);
		if (!Binding)
		{
			return nullptr;
		}
		for (UMovieSceneTrack* Track : Binding->GetTracks())
		{
			if (UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track))
			{
				if (PropertyTrack->GetPropertyName() == PropertyName)
				{
					return PropertyTrack;
				}
			}
		}
		return nullptr;
	}

	void DiscardPossessable(UMovieScene* MovieScene, const FGuid& Guid){
		if (!MovieScene || !Guid.IsValid())
		{
			return;
		}
		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		if (FMovieSceneBinding* Binding = MovieScene->FindBinding(Guid))
		{
			TArray<UMovieSceneTrack*> Tracks(Binding->GetTracks());
			for (UMovieSceneTrack* Track : Tracks)
			{
				if (!Track)
				{
					continue;
				}
				MovieScene->RemoveTrack(*Track);
				FUnrealMCPUtils::ReleaseToTransient(Track);
			}
		}
		MovieScene->RemovePossessable(Guid);
	}

	int32 ChannelKeyCount(const FMovieSceneFloatChannel& Channel){
		return Channel.GetNumKeys();
	}

	int32 CountTrackKeys(const UMovieSceneTrack* Track){
		const UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track);
		if (!PropertyTrack)
		{
			return 0;
		}

		int32 Count = 0;
		for (UMovieSceneSection* Section : PropertyTrack->GetAllSections())
		{
			if (!Section)
			{
				continue;
			}
			if (const UMovieSceneFloatSection* FloatSection = Cast<UMovieSceneFloatSection>(Section))
			{
				Count += ChannelKeyCount(FloatSection->GetChannel());
			}
			else if (const UMovieSceneBoolSection* BoolSection = Cast<UMovieSceneBoolSection>(Section))
			{
				Count += BoolSection->GetChannel().GetNumKeys();
			}
			else if (const UMovieSceneByteSection* ByteSection = Cast<UMovieSceneByteSection>(Section))
			{
				Count += ByteSection->ByteCurve.GetNumKeys();
			}
			else if (const UMovieSceneColorSection* ColorSection = Cast<UMovieSceneColorSection>(Section))
			{
				Count += ChannelKeyCount(ColorSection->GetRedChannel());
			}
			else if (const UMovieScene2DTransformSection* TransformSection = Cast<UMovieScene2DTransformSection>(Section))
			{
				Count += FMath::Max3(
					ChannelKeyCount(TransformSection->Translation[0]),
					ChannelKeyCount(TransformSection->Scale[0]),
					ChannelKeyCount(TransformSection->Rotation));
			}
			else if (const UMovieSceneMarginSection* MarginSection = Cast<UMovieSceneMarginSection>(Section))
			{
				Count += ChannelKeyCount(MarginSection->LeftCurve);
			}
			else if (const UMovieSceneVectorSection* VectorSection = Cast<UMovieSceneVectorSection>(Section))
			{
				if (VectorSection->GetChannelsUsed() > 0)
				{
					Count += ChannelKeyCount(VectorSection->GetChannel(0));
				}
			}
			else if (const UMovieSceneIntegerSection* IntegerSection = Cast<UMovieSceneIntegerSection>(Section))
			{
				Count += IntegerSection->GetChannel().GetNumKeys();
			}
			else if (const UMovieSceneStringSection* StringSection = Cast<UMovieSceneStringSection>(Section))
			{
				Count += StringSection->GetChannel().GetNumKeys();
			}
			else if (const UMovieSceneObjectPropertySection* ObjectSection = Cast<UMovieSceneObjectPropertySection>(Section))
			{
				Count += ObjectSection->ObjectChannel.GetData().GetTimes().Num();
			}
			else if (const UMovieScene3DTransformSection* Transform3DSection = Cast<UMovieScene3DTransformSection>(Section))
			{
				if (const FMovieSceneFloatChannel* Channel = Transform3DSection->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(0))
				{
					Count += Channel->GetNumKeys();
				}
			}
		}
		return Count;
	}

	void AppendTrackJson(
		TArray<TSharedPtr<FJsonValue>>& OutTracks,
		const UWidgetAnimation* Animation,
		const FString& WidgetName,
		bool bSlot,
		const UMovieSceneTrack* Track){
		if (const UMovieSceneWidgetMaterialTrack* MaterialTrack = Cast<UMovieSceneWidgetMaterialTrack>(Track))
		{
			FString PropertyPath;
			for (const FName& Part : MaterialTrack->GetBrushPropertyNamePath())
			{
				if (!PropertyPath.IsEmpty())
				{
					PropertyPath += TEXT(".");
				}
				PropertyPath += Part.ToString();
			}
			const UMovieSceneParameterSection* Section = nullptr;
			for (UMovieSceneSection* Candidate : MaterialTrack->GetAllSections())
			{
				Section = Cast<UMovieSceneParameterSection>(Candidate);
				if (Section)
				{
					break;
				}
			}
			auto AddMaterial = [&](const FString& Parameter, const TCHAR* ParameterType, int32 KeyCount)
			{
				TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
				Json->SetStringField(TEXT("animation"), Animation->GetName());
				Json->SetStringField(TEXT("widget"), WidgetName);
				Json->SetBoolField(TEXT("slot"), bSlot);
				Json->SetStringField(TEXT("property"), PropertyPath);
				Json->SetStringField(TEXT("type"), TEXT("material"));
				Json->SetStringField(TEXT("parameter"), Parameter);
				Json->SetStringField(TEXT("parameter_type"), ParameterType);
				Json->SetStringField(TEXT("class"), Track->GetClass()->GetPathName());
				Json->SetNumberField(TEXT("key_count"), KeyCount);
				OutTracks.Add(MakeShareable(new FJsonValueObject(Json)));
			};
			if (Section)
			{
				for (const FScalarParameterNameAndCurve& Item : Section->GetScalarParameterNamesAndCurves())
				{
					AddMaterial(Item.ParameterName.ToString(), TEXT("scalar"), Item.ParameterCurve.GetNumKeys());
				}
				for (const FBoolParameterNameAndCurve& Item : Section->GetBoolParameterNamesAndCurves())
				{
					AddMaterial(Item.ParameterName.ToString(), TEXT("bool"), Item.ParameterCurve.GetNumKeys());
				}
				for (const FVectorParameterNameAndCurves& Item : Section->GetVectorParameterNamesAndCurves())
				{
					AddMaterial(Item.ParameterName.ToString(), TEXT("vector"), Item.XCurve.GetNumKeys());
				}
				for (const FColorParameterNameAndCurves& Item : Section->GetColorParameterNamesAndCurves())
				{
					AddMaterial(Item.ParameterName.ToString(), TEXT("color"), Item.RedCurve.GetNumKeys());
				}
			}
			return;
		}

		const UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track);
		TSharedPtr<FJsonObject> Json = MakeShared<FJsonObject>();
		Json->SetStringField(TEXT("animation"), Animation->GetName());
		Json->SetStringField(TEXT("widget"), WidgetName);
		Json->SetBoolField(TEXT("slot"), bSlot);
		Json->SetStringField(TEXT("property"), PropertyTrack ? PropertyTrack->GetPropertyName().ToString() : FString());
		Json->SetStringField(TEXT("type"), TrackKindName(KindFromTrack(Track)));
		Json->SetStringField(TEXT("class"), Track && Track->GetClass() ? Track->GetClass()->GetPathName() : FString());
		if (const UMovieSceneVectorTrack* VectorTrack = Cast<UMovieSceneVectorTrack>(Track))
		{
			Json->SetNumberField(TEXT("channels"), VectorTrack->GetNumChannelsUsed());
		}
		if (const UMovieSceneObjectPropertyTrack* ObjectTrack = Cast<UMovieSceneObjectPropertyTrack>(Track))
		{
			Json->SetStringField(TEXT("object_class"), ObjectTrack->PropertyClass ? ObjectTrack->PropertyClass->GetPathName() : FString());
		}
		Json->SetNumberField(TEXT("key_count"), CountTrackKeys(Track));
		OutTracks.Add(MakeShareable(new FJsonValueObject(Json)));
	}

	void RemoveAnimationEventNodes(UWidgetBlueprint* WidgetBlueprint, FName AnimationName){
		TArray<UK2Node_WidgetAnimationEvent*> Nodes;
		FBlueprintEditorUtils::GetAllNodesOfClass<UK2Node_WidgetAnimationEvent>(WidgetBlueprint, Nodes);
		for (UK2Node_WidgetAnimationEvent* Node : Nodes)
		{
			if (Node && Node->AnimationPropertyName == AnimationName)
			{
				FBlueprintEditorUtils::RemoveNode(WidgetBlueprint, Node, true);
			}
		}
	}

	bool ReadVector2(const TSharedPtr<FJsonObject>& Key, const TCHAR* Field, FVector2D& OutValue, bool& bPresent, FString& OutError){
		bPresent = Key->HasField(Field);
		if (!bPresent)
		{
			return true;
		}
		const TSharedPtr<FJsonObject>* Object = nullptr;
		if (!Key->TryGetObjectField(Field, Object) || !Object || !Object->IsValid())
		{
			OutError = FString::Printf(TEXT("%s must be an object with x and y"), Field);
			return false;
		}
		double X = 0.0;
		double Y = 0.0;
		if (!(*Object)->TryGetNumberField(TEXT("x"), X) || !(*Object)->TryGetNumberField(TEXT("y"), Y))
		{
			OutError = FString::Printf(TEXT("%s requires x and y"), Field);
			return false;
		}
		OutValue = FVector2D(X, Y);
		return true;
	}

	FMovieSceneFloatChannel* MutableFloatChannel(UMovieSceneSection* Section, int32 Index){
		if (!Section)
		{
			return nullptr;
		}
		if (FMovieSceneFloatChannel* Channel = Section->GetChannelProxy().GetChannel<FMovieSceneFloatChannel>(Index))
		{
			return Channel;
		}
		if (UMovieSceneFloatSection* FloatSection = Cast<UMovieSceneFloatSection>(Section))
		{
			return Index == 0 ? const_cast<FMovieSceneFloatChannel*>(&FloatSection->GetChannel()) : nullptr;
		}
		if (UMovieSceneColorSection* ColorSection = Cast<UMovieSceneColorSection>(Section))
		{
			switch (Index)
			{
			case 0: return const_cast<FMovieSceneFloatChannel*>(&ColorSection->GetRedChannel());
			case 1: return const_cast<FMovieSceneFloatChannel*>(&ColorSection->GetGreenChannel());
			case 2: return const_cast<FMovieSceneFloatChannel*>(&ColorSection->GetBlueChannel());
			case 3: return const_cast<FMovieSceneFloatChannel*>(&ColorSection->GetAlphaChannel());
			default: break;
			}
		}
		return nullptr;
	}

	UMovieSceneSection* PrimarySection(UMovieScenePropertyTrack* Track, UMovieScene* MovieScene){
		TArray<UMovieSceneSection*> Sections(Track->GetAllSections());
		UMovieSceneSection* Primary = Sections.Num() > 0 ? Sections[0] : nullptr;
		for (int32 Index = 1; Index < Sections.Num(); ++Index)
		{
			if (!Sections[Index])
			{
				continue;
			}
			Track->RemoveSection(*Sections[Index]);
			Sections[Index]->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
		}
		if (!Primary)
		{
			Primary = Track->CreateNewSection();
			if (Primary)
			{
				Primary->SetRange(MovieScene->GetPlaybackRange());
				Track->AddSection(*Primary);
				Track->SetSectionToKey(Primary);
			}
		}
		return Primary;
	}

	FString EnumShortName(const UEnum* Enum, int64 Value){
		if (!Enum)
		{
			return FString();
		}
		return FUnrealMCPUtils::EnumeratorShortName(Enum->GetNameStringByValue(Value));
	}

	FUnrealMCPStatus ResolveByteValue(const TSharedPtr<FJsonObject>& Key, UEnum* Enum, uint8& OutValue){
		FString Text;
		double Number = 0.0;
		if (Key->TryGetStringField(TEXT("value"), Text))
		{
			if (!Enum)
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("byte value must be an integer when the property has no enum"));
			}
			for (int32 Index = 0; Index < Enum->NumEnums(); ++Index)
			{
				const FString FullName = Enum->GetNameStringByIndex(Index);
				if (FullName.EndsWith(TEXT("_MAX")))
				{
					continue;
				}
				const FString ShortName = FUnrealMCPUtils::EnumeratorShortName(FullName);
				const FString DisplayName = Enum->GetDisplayNameTextByIndex(Index).ToString();
				if (FullName.Equals(Text) || ShortName.Equals(Text) || DisplayName.Equals(Text))
				{
					const int64 Value = Enum->GetValueByIndex(Index);
					if (Value < 0 || Value > 255)
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("enum value '%s' does not fit in a byte"), *Text));
					}
					OutValue = static_cast<uint8>(Value);
					return FUnrealMCPStatus::Ok();
				}
			}
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("unknown enum value '%s'"), *Text));
		}
		if (!Key->TryGetNumberField(TEXT("value"), Number) || !FMath::IsNearlyEqual(Number, FMath::RoundToDouble(Number)) || Number < 0.0 || Number > 255.0)
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("byte value must be an integer from 0 to 255 or an enum name"));
		}
		OutValue = static_cast<uint8>(FMath::RoundToInt(Number));
		if (Enum && Enum->GetIndexByValue(OutValue) == INDEX_NONE)
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("value %d is not a member of %s"), OutValue, *Enum->GetName()));
		}
		return FUnrealMCPStatus::Ok();
	}

	FUnrealMCPStatus ReadBoolValue(const TSharedPtr<FJsonObject>& Key, bool& OutValue){
		if (Key->TryGetBoolField(TEXT("value"), OutValue))
		{
			return FUnrealMCPStatus::Ok();
		}
		double Number = 0.0;
		if (Key->TryGetNumberField(TEXT("value"), Number) && (Number == 0.0 || Number == 1.0))
		{
			OutValue = Number != 0.0;
			return FUnrealMCPStatus::Ok();
		}
		return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("bool key value must be true or false"));
	}

	TArray<TSharedPtr<FJsonValue>> KeysFromSection(const UMovieScene* MovieScene, UMovieSceneSection* Section, TrackKind Kind, UEnum* Enum){
		TArray<TSharedPtr<FJsonValue>> Keys;
		if (!Section)
		{
			return Keys;
		}

		if (Kind == TrackKind::Float)
		{
			if (const FMovieSceneFloatChannel* Channel = MutableFloatChannel(Section, 0))
			{
				const TMovieSceneChannelData<const FMovieSceneFloatValue> Data = Channel->GetData();
				const TArrayView<const FFrameNumber> Times = Data.GetTimes();
				const TArrayView<const FMovieSceneFloatValue> Values = Data.GetValues();
				for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
				{
					TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[Index]);
					Key->SetNumberField(TEXT("value"), Values[Index].Value);
					Key->SetNumberField(TEXT("arrive"), Values[Index].Tangent.ArriveTangent);
					Key->SetNumberField(TEXT("leave"), Values[Index].Tangent.LeaveTangent);
					Keys.Add(MakeShareable(new FJsonValueObject(Key)));
				}
			}
		}
		else if (Kind == TrackKind::Bool)
		{
			if (UMovieSceneBoolSection* BoolSection = Cast<UMovieSceneBoolSection>(Section))
			{
				const auto Data = BoolSection->GetChannel().GetData();
				const auto Times = Data.GetTimes();
				const auto Values = Data.GetValues();
				for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
				{
					TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[Index]);
					Key->SetBoolField(TEXT("value"), Values[Index]);
					Keys.Add(MakeShareable(new FJsonValueObject(Key)));
				}
			}
		}
		else if (Kind == TrackKind::Byte)
		{
			if (UMovieSceneByteSection* ByteSection = Cast<UMovieSceneByteSection>(Section))
			{
				const auto Data = ByteSection->ByteCurve.GetData();
				const auto Times = Data.GetTimes();
				const auto Values = Data.GetValues();
				for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
				{
					TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[Index]);
					Key->SetNumberField(TEXT("value"), Values[Index]);
					const FString Name = EnumShortName(Enum, Values[Index]);
					if (!Name.IsEmpty())
					{
						Key->SetStringField(TEXT("name"), Name);
					}
					Keys.Add(MakeShareable(new FJsonValueObject(Key)));
				}
			}
		}
		else if (Kind == TrackKind::Color)
		{
			FMovieSceneFloatChannel* Channels[4] = {
				MutableFloatChannel(Section, 0),
				MutableFloatChannel(Section, 1),
				MutableFloatChannel(Section, 2),
				MutableFloatChannel(Section, 3)
			};
			if (!Channels[0] || !Channels[1] || !Channels[2] || !Channels[3])
			{
				return Keys;
			}
			TArray<FFrameNumber> Frames;
			for (FMovieSceneFloatChannel* Channel : Channels)
			{
				AppendFrames(*Channel, Frames);
			}
			Frames.Sort();
			for (FFrameNumber Frame : Frames)
			{
				float Red = 0.0f;
				float Green = 0.0f;
				float Blue = 0.0f;
				float Alpha = 0.0f;
				if (!FindChannelValue(*Channels[0], Frame, Red)
					|| !FindChannelValue(*Channels[1], Frame, Green)
					|| !FindChannelValue(*Channels[2], Frame, Blue)
					|| !FindChannelValue(*Channels[3], Frame, Alpha))
				{
					continue;
				}
				TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Frame);
				Key->SetNumberField(TEXT("r"), Red);
				Key->SetNumberField(TEXT("g"), Green);
				Key->SetNumberField(TEXT("b"), Blue);
				Key->SetNumberField(TEXT("a"), Alpha);
				TSharedPtr<FJsonObject> Arrive = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> Leave = MakeShared<FJsonObject>();
				const TCHAR* ColorFields[] = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
				for (int32 ChannelIndex = 0; ChannelIndex < 4; ++ChannelIndex)
				{
					PutFieldTangents(Arrive, Leave, ColorFields[ChannelIndex], *Channels[ChannelIndex], Frame);
				}
				Key->SetObjectField(TEXT("arrive"), Arrive);
				Key->SetObjectField(TEXT("leave"), Leave);
				Keys.Add(MakeShareable(new FJsonValueObject(Key)));
			}
		}
		else if (Kind == TrackKind::Transform)
		{
			UMovieScene2DTransformSection* TransformSection = Cast<UMovieScene2DTransformSection>(Section);
			if (!TransformSection)
			{
				return Keys;
			}
			const EMovieScene2DTransformChannel Mask = TransformSection->GetMask().GetChannels();
			TArray<FFrameNumber> Frames;
			if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Translation))
			{
				AppendFrames(TransformSection->Translation[0], Frames);
				AppendFrames(TransformSection->Translation[1], Frames);
			}
			if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Rotation))
			{
				AppendFrames(TransformSection->Rotation, Frames);
			}
			if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Scale))
			{
				AppendFrames(TransformSection->Scale[0], Frames);
				AppendFrames(TransformSection->Scale[1], Frames);
			}
			if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Shear))
			{
				AppendFrames(TransformSection->Shear[0], Frames);
				AppendFrames(TransformSection->Shear[1], Frames);
			}
			Frames.Sort();
			for (FFrameNumber Frame : Frames)
			{
				TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Frame);
				bool bAny = false;
				float X = 0.0f;
				float Y = 0.0f;
				if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Translation)
					&& FindChannelValue(TransformSection->Translation[0], Frame, X)
					&& FindChannelValue(TransformSection->Translation[1], Frame, Y))
				{
					SetVectorField(Key, TEXT("translation"), X, Y);
					bAny = true;
				}
				if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Rotation)
					&& FindChannelValue(TransformSection->Rotation, Frame, X))
				{
					Key->SetNumberField(TEXT("rotation"), X);
					bAny = true;
				}
				if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Scale)
					&& FindChannelValue(TransformSection->Scale[0], Frame, X)
					&& FindChannelValue(TransformSection->Scale[1], Frame, Y))
				{
					SetVectorField(Key, TEXT("scale"), X, Y);
					bAny = true;
				}
				if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Shear)
					&& FindChannelValue(TransformSection->Shear[0], Frame, X)
					&& FindChannelValue(TransformSection->Shear[1], Frame, Y))
				{
					SetVectorField(Key, TEXT("shear"), X, Y);
					bAny = true;
				}
				if (bAny)
				{
					TSharedPtr<FJsonObject> Arrive = MakeShared<FJsonObject>();
					TSharedPtr<FJsonObject> Leave = MakeShared<FJsonObject>();
					if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Translation))
					{
						TSharedPtr<FJsonObject> ArriveTranslation = MakeShared<FJsonObject>();
						TSharedPtr<FJsonObject> LeaveTranslation = MakeShared<FJsonObject>();
						PutFieldTangents(ArriveTranslation, LeaveTranslation, TEXT("x"), TransformSection->Translation[0], Frame);
						PutFieldTangents(ArriveTranslation, LeaveTranslation, TEXT("y"), TransformSection->Translation[1], Frame);
						Arrive->SetObjectField(TEXT("translation"), ArriveTranslation);
						Leave->SetObjectField(TEXT("translation"), LeaveTranslation);
					}
					if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Rotation))
					{
						PutFieldTangents(Arrive, Leave, TEXT("rotation"), TransformSection->Rotation, Frame);
					}
					if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Scale))
					{
						TSharedPtr<FJsonObject> ArriveScale = MakeShared<FJsonObject>();
						TSharedPtr<FJsonObject> LeaveScale = MakeShared<FJsonObject>();
						PutFieldTangents(ArriveScale, LeaveScale, TEXT("x"), TransformSection->Scale[0], Frame);
						PutFieldTangents(ArriveScale, LeaveScale, TEXT("y"), TransformSection->Scale[1], Frame);
						Arrive->SetObjectField(TEXT("scale"), ArriveScale);
						Leave->SetObjectField(TEXT("scale"), LeaveScale);
					}
					if (EnumHasAnyFlags(Mask, EMovieScene2DTransformChannel::Shear))
					{
						TSharedPtr<FJsonObject> ArriveShear = MakeShared<FJsonObject>();
						TSharedPtr<FJsonObject> LeaveShear = MakeShared<FJsonObject>();
						PutFieldTangents(ArriveShear, LeaveShear, TEXT("x"), TransformSection->Shear[0], Frame);
						PutFieldTangents(ArriveShear, LeaveShear, TEXT("y"), TransformSection->Shear[1], Frame);
						Arrive->SetObjectField(TEXT("shear"), ArriveShear);
						Leave->SetObjectField(TEXT("shear"), LeaveShear);
					}
					Key->SetObjectField(TEXT("arrive"), Arrive);
					Key->SetObjectField(TEXT("leave"), Leave);
					Keys.Add(MakeShareable(new FJsonValueObject(Key)));
				}
			}
		}
		else if (Kind == TrackKind::Margin)
		{
			UMovieSceneMarginSection* MarginSection = Cast<UMovieSceneMarginSection>(Section);
			if (!MarginSection)
			{
				return Keys;
			}
			TArray<FFrameNumber> Frames;
			AppendFrames(MarginSection->LeftCurve, Frames);
			AppendFrames(MarginSection->TopCurve, Frames);
			AppendFrames(MarginSection->RightCurve, Frames);
			AppendFrames(MarginSection->BottomCurve, Frames);
			Frames.Sort();
			for (FFrameNumber Frame : Frames)
			{
				float Left = 0.0f;
				float Top = 0.0f;
				float Right = 0.0f;
				float Bottom = 0.0f;
				if (!FindChannelValue(MarginSection->LeftCurve, Frame, Left)
					|| !FindChannelValue(MarginSection->TopCurve, Frame, Top)
					|| !FindChannelValue(MarginSection->RightCurve, Frame, Right)
					|| !FindChannelValue(MarginSection->BottomCurve, Frame, Bottom))
				{
					continue;
				}
				TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Frame);
				Key->SetNumberField(TEXT("left"), Left);
				Key->SetNumberField(TEXT("top"), Top);
				Key->SetNumberField(TEXT("right"), Right);
				Key->SetNumberField(TEXT("bottom"), Bottom);
				TSharedPtr<FJsonObject> Arrive = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> Leave = MakeShared<FJsonObject>();
				PutFieldTangents(Arrive, Leave, TEXT("left"), MarginSection->LeftCurve, Frame);
				PutFieldTangents(Arrive, Leave, TEXT("top"), MarginSection->TopCurve, Frame);
				PutFieldTangents(Arrive, Leave, TEXT("right"), MarginSection->RightCurve, Frame);
				PutFieldTangents(Arrive, Leave, TEXT("bottom"), MarginSection->BottomCurve, Frame);
				Key->SetObjectField(TEXT("arrive"), Arrive);
				Key->SetObjectField(TEXT("leave"), Leave);
				Keys.Add(MakeShareable(new FJsonValueObject(Key)));
			}
		}
		else if (Kind == TrackKind::Vector)
		{
			UMovieSceneVectorSection* VectorSection = Cast<UMovieSceneVectorSection>(Section);
			const int32 ChannelCount = VectorSection ? VectorSection->GetChannelsUsed() : 0;
			if (!VectorSection || ChannelCount < 2)
			{
				return Keys;
			}
			FMovieSceneFloatChannel* Channels[4] = {};
			TArray<FFrameNumber> Frames;
			for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
			{
				Channels[ChannelIndex] = MutableFloatChannel(Section, ChannelIndex);
				if (!Channels[ChannelIndex])
				{
					return Keys;
				}
				AppendFrames(*Channels[ChannelIndex], Frames);
			}
			Frames.Sort();
			const TCHAR* Fields[] = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") };
			for (FFrameNumber Frame : Frames)
			{
				float Values[4] = {};
				bool bComplete = true;
				for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
				{
					if (!FindChannelValue(*Channels[ChannelIndex], Frame, Values[ChannelIndex]))
					{
						bComplete = false;
						break;
					}
				}
				if (!bComplete)
				{
					continue;
				}
				TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Frame);
				for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
				{
					Key->SetNumberField(Fields[ChannelIndex], Values[ChannelIndex]);
				}
				TSharedPtr<FJsonObject> Arrive = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> Leave = MakeShared<FJsonObject>();
				for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
				{
					PutFieldTangents(Arrive, Leave, Fields[ChannelIndex], *Channels[ChannelIndex], Frame);
				}
				Key->SetObjectField(TEXT("arrive"), Arrive);
				Key->SetObjectField(TEXT("leave"), Leave);
				Keys.Add(MakeShareable(new FJsonValueObject(Key)));
			}
		}
		else if (Kind == TrackKind::Integer)
		{
			FMovieSceneIntegerChannel* Channel = Section->GetChannelProxy().GetChannel<FMovieSceneIntegerChannel>(0);
			if (!Channel)
			{
				return Keys;
			}
			const auto Data = Channel->GetData();
			const auto Times = Data.GetTimes();
			const auto Values = Data.GetValues();
			for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
			{
				TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[Index]);
				Key->SetNumberField(TEXT("value"), Values[Index]);
				Keys.Add(MakeShareable(new FJsonValueObject(Key)));
			}
		}
		else if (Kind == TrackKind::String)
		{
			FMovieSceneStringChannel* Channel = Section->GetChannelProxy().GetChannel<FMovieSceneStringChannel>(0);
			if (!Channel)
			{
				return Keys;
			}
			const auto Data = Channel->GetData();
			const auto Times = Data.GetTimes();
			const auto Values = Data.GetValues();
			for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
			{
				TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[Index]);
				Key->SetStringField(TEXT("value"), Values[Index]);
				Keys.Add(MakeShareable(new FJsonValueObject(Key)));
			}
		}
		else if (Kind == TrackKind::Object)
		{
			UMovieSceneObjectPropertySection* ObjectSection = Cast<UMovieSceneObjectPropertySection>(Section);
			if (!ObjectSection)
			{
				return Keys;
			}
			const auto Data = ObjectSection->ObjectChannel.GetData();
			const auto Times = Data.GetTimes();
			const auto Values = Data.GetValues();
			for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
			{
				TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[Index]);
				UObject* Object = Values[Index].Get();
				if (!Object)
				{
					const FSoftObjectPath SoftPath = Values[Index].GetSoftPtr().ToSoftObjectPath();
					if (SoftPath.IsValid())
					{
						Key->SetStringField(TEXT("value"), SoftPath.ToString());
					}
					else
					{
						Key->SetField(TEXT("value"), MakeShared<FJsonValueNull>());
					}
				}
				else
				{
					Key->SetStringField(TEXT("value"), Object->GetPathName());
				}
				Keys.Add(MakeShareable(new FJsonValueObject(Key)));
			}
		}
		else if (Kind == TrackKind::Transform3D)
		{
			FMovieSceneFloatChannel* Channels[9] = {};
			TArray<FFrameNumber> Frames;
			for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
			{
				Channels[ChannelIndex] = MutableFloatChannel(Section, ChannelIndex);
				if (!Channels[ChannelIndex])
				{
					return Keys;
				}
				AppendFrames(*Channels[ChannelIndex], Frames);
			}
			Frames.Sort();
			for (FFrameNumber Frame : Frames)
			{
				float Values[9] = {};
				bool bComplete = true;
				for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
				{
					if (!FindChannelValue(*Channels[ChannelIndex], Frame, Values[ChannelIndex]))
					{
						bComplete = false;
						break;
					}
				}
				if (!bComplete)
				{
					continue;
				}
				TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Frame);
				TSharedPtr<FJsonObject> Location = MakeShared<FJsonObject>();
				Location->SetNumberField(TEXT("x"), Values[0]);
				Location->SetNumberField(TEXT("y"), Values[1]);
				Location->SetNumberField(TEXT("z"), Values[2]);
				TSharedPtr<FJsonObject> Rotation = MakeShared<FJsonObject>();
				Rotation->SetNumberField(TEXT("roll"), Values[3]);
				Rotation->SetNumberField(TEXT("pitch"), Values[4]);
				Rotation->SetNumberField(TEXT("yaw"), Values[5]);
				TSharedPtr<FJsonObject> Scale = MakeShared<FJsonObject>();
				Scale->SetNumberField(TEXT("x"), Values[6]);
				Scale->SetNumberField(TEXT("y"), Values[7]);
				Scale->SetNumberField(TEXT("z"), Values[8]);
				Key->SetObjectField(TEXT("location"), Location);
				Key->SetObjectField(TEXT("rotation"), Rotation);
				Key->SetObjectField(TEXT("scale"), Scale);
				TSharedPtr<FJsonObject> ArriveLocation = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> LeaveLocation = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> ArriveRotation = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> LeaveRotation = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> ArriveScale = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> LeaveScale = MakeShared<FJsonObject>();
				const TCHAR* LocationFields[] = { TEXT("x"), TEXT("y"), TEXT("z") };
				const TCHAR* RotationFields[] = { TEXT("roll"), TEXT("pitch"), TEXT("yaw") };
				for (int32 ChannelIndex = 0; ChannelIndex < 3; ++ChannelIndex)
				{
					PutFieldTangents(ArriveLocation, LeaveLocation, LocationFields[ChannelIndex], *Channels[ChannelIndex], Frame);
					PutFieldTangents(ArriveRotation, LeaveRotation, RotationFields[ChannelIndex], *Channels[ChannelIndex + 3], Frame);
					PutFieldTangents(ArriveScale, LeaveScale, LocationFields[ChannelIndex], *Channels[ChannelIndex + 6], Frame);
				}
				TSharedPtr<FJsonObject> Arrive = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> Leave = MakeShared<FJsonObject>();
				Arrive->SetObjectField(TEXT("location"), ArriveLocation);
				Arrive->SetObjectField(TEXT("rotation"), ArriveRotation);
				Arrive->SetObjectField(TEXT("scale"), ArriveScale);
				Leave->SetObjectField(TEXT("location"), LeaveLocation);
				Leave->SetObjectField(TEXT("rotation"), LeaveRotation);
				Leave->SetObjectField(TEXT("scale"), LeaveScale);
				Key->SetObjectField(TEXT("arrive"), Arrive);
				Key->SetObjectField(TEXT("leave"), Leave);
				Keys.Add(MakeShareable(new FJsonValueObject(Key)));
			}
		}
		return Keys;
	}

	FUnrealMCPStatus WriteKeys(UMovieScene* MovieScene, UMovieSceneSection* Section, TrackKind Kind, UEnum* Enum, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp){
		FUnrealMCPUtils::PrepareTransactional(Section);
		TArray<FFrameNumber> Frames;
		Frames.Reserve(Keys.Num());
		for (const FUnrealMCPTimedKey& Key : Keys)
		{
			Frames.Add(Key.Frame);
		}
		if (Interp != EUnrealMCPKeyInterp::Cubic && KeysHaveTangents(Keys))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("arrive and leave tangents require cubic interpolation"));
		}

		if (Kind == TrackKind::Float)
		{
			FMovieSceneFloatChannel* Channel = MutableFloatChannel(Section, 0);
			if (!Channel)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("float track has no channel"));
			}
			TArray<float> Values;
			Values.Reserve(Keys.Num());
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				double Value = 0.0;
				if (!Key.Object->TryGetNumberField(TEXT("value"), Value) || !FMath::IsFinite(Value))
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("float key value must be a finite number"));
				}
				Values.Add(static_cast<float>(Value));
			}
			FUnrealMCPUtils::ReplaceFloatChannel(*Channel, Frames, Values, Interp);
			const FUnrealMCPStatus TangentError = ApplyScalarTangents(*Channel, Keys);
			if (!TangentError.bOk)
			{
				return TangentError;
			}
		}
		else if (Kind == TrackKind::Bool)
		{
			UMovieSceneBoolSection* BoolSection = Cast<UMovieSceneBoolSection>(Section);
			if (!BoolSection)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("bool track has no section"));
			}
			FMovieSceneBoolChannel& Channel = BoolSection->GetChannel();
			Channel.GetData().Reset();
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				bool Value = false;
				const FUnrealMCPStatus Error = ReadBoolValue(Key.Object, Value);
				if (!Error.bOk)
				{
					return Error;
				}
				Channel.GetData().AddKey(Key.Frame, Value);
			}
		}
		else if (Kind == TrackKind::Byte)
		{
			UMovieSceneByteSection* ByteSection = Cast<UMovieSceneByteSection>(Section);
			if (!ByteSection)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("byte track has no section"));
			}
			ByteSection->ByteCurve.SetEnum(Enum);
			ByteSection->ByteCurve.GetData().Reset();
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				uint8 Value = 0;
				const FUnrealMCPStatus Error = ResolveByteValue(Key.Object, Enum, Value);
				if (!Error.bOk)
				{
					return Error;
				}
				ByteSection->ByteCurve.GetData().AddKey(Key.Frame, Value);
			}
		}
		else if (Kind == TrackKind::Color)
		{
			FMovieSceneFloatChannel* Channels[4] = {
				MutableFloatChannel(Section, 0),
				MutableFloatChannel(Section, 1),
				MutableFloatChannel(Section, 2),
				MutableFloatChannel(Section, 3)
			};
			if (!Channels[0] || !Channels[1] || !Channels[2] || !Channels[3])
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("color track has no channels"));
			}
			TArray<float> Red, Green, Blue, Alpha;
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				double R = 0.0;
				double G = 0.0;
				double B = 0.0;
				double A = 0.0;
				if (!Key.Object->TryGetNumberField(TEXT("r"), R)
					|| !Key.Object->TryGetNumberField(TEXT("g"), G)
					|| !Key.Object->TryGetNumberField(TEXT("b"), B)
					|| !Key.Object->TryGetNumberField(TEXT("a"), A))
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("color key requires r, g, b, and a"));
				}
				Red.Add(static_cast<float>(R));
				Green.Add(static_cast<float>(G));
				Blue.Add(static_cast<float>(B));
				Alpha.Add(static_cast<float>(A));
			}
			FUnrealMCPUtils::ReplaceFloatChannel(*Channels[0], Frames, Red, Interp);
			FUnrealMCPUtils::ReplaceFloatChannel(*Channels[1], Frames, Green, Interp);
			FUnrealMCPUtils::ReplaceFloatChannel(*Channels[2], Frames, Blue, Interp);
			FUnrealMCPUtils::ReplaceFloatChannel(*Channels[3], Frames, Alpha, Interp);
			const TCHAR* ColorTangentFields[] = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
			for (int32 ChannelIndex = 0; ChannelIndex < 4; ++ChannelIndex)
			{
				const FUnrealMCPStatus TangentError = ApplyComponentTangents(*Channels[ChannelIndex], Keys, ColorTangentFields[ChannelIndex]);
				if (!TangentError.bOk)
				{
					return TangentError;
				}
			}
		}
		else if (Kind == TrackKind::Transform)
		{
			UMovieScene2DTransformSection* TransformSection = Cast<UMovieScene2DTransformSection>(Section);
			if (!TransformSection)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("transform track has no section"));
			}
			uint8 FieldMask = 0;
			if (Keys.Num() > 0)
			{
				auto MaskOf = [](const TSharedPtr<FJsonObject>& Key) -> uint8
				{
					uint8 Mask = 0;
					if (Key->HasField(TEXT("translation"))) Mask |= 1;
					if (Key->HasField(TEXT("rotation"))) Mask |= 2;
					if (Key->HasField(TEXT("scale"))) Mask |= 4;
					if (Key->HasField(TEXT("shear"))) Mask |= 8;
					return Mask;
				};
				FieldMask = MaskOf(Keys[0].Object);
				if (FieldMask == 0)
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("transform key requires translation, rotation, scale, or shear"));
				}
				for (const FUnrealMCPTimedKey& Key : Keys)
				{
					if (MaskOf(Key.Object) != FieldMask)
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("transform keys must use the same set of fields"));
					}
				}
			}

			TArray<float> TranslationX, TranslationY, Rotation, ScaleX, ScaleY, ShearX, ShearY;
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				FString Error;
				bool bPresent = false;
				FVector2D Vector = FVector2D::ZeroVector;
				if (FieldMask & 1)
				{
					if (!ReadVector2(Key.Object, TEXT("translation"), Vector, bPresent, Error) || !bPresent)
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("translation requires x and y") : Error);
					}
					TranslationX.Add(Vector.X);
					TranslationY.Add(Vector.Y);
				}
				if (FieldMask & 2)
				{
					double Angle = 0.0;
					if (!Key.Object->TryGetNumberField(TEXT("rotation"), Angle))
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("rotation must be a number"));
					}
					Rotation.Add(static_cast<float>(Angle));
				}
				if (FieldMask & 4)
				{
					if (!ReadVector2(Key.Object, TEXT("scale"), Vector, bPresent, Error) || !bPresent)
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("scale requires x and y") : Error);
					}
					ScaleX.Add(Vector.X);
					ScaleY.Add(Vector.Y);
				}
				if (FieldMask & 8)
				{
					if (!ReadVector2(Key.Object, TEXT("shear"), Vector, bPresent, Error) || !bPresent)
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), Error.IsEmpty() ? TEXT("shear requires x and y") : Error);
					}
					ShearX.Add(Vector.X);
					ShearY.Add(Vector.Y);
				}
			}

			EMovieScene2DTransformChannel ChannelMask = EMovieScene2DTransformChannel::None;
			auto WritePair = [&](FMovieSceneFloatChannel& X, FMovieSceneFloatChannel& Y, const TArray<float>& ValuesX, const TArray<float>& ValuesY, EMovieScene2DTransformChannel Flag)
			{
				if (ValuesX.Num() == 0)
				{
					X.GetData().Reset();
					Y.GetData().Reset();
					return;
				}
				ChannelMask |= Flag;
				FUnrealMCPUtils::ReplaceFloatChannel(X, Frames, ValuesX, Interp);
				FUnrealMCPUtils::ReplaceFloatChannel(Y, Frames, ValuesY, Interp);
			};
			WritePair(TransformSection->Translation[0], TransformSection->Translation[1], TranslationX, TranslationY, EMovieScene2DTransformChannel::Translation);
			if (Rotation.Num() == 0)
			{
				TransformSection->Rotation.GetData().Reset();
			}
			else
			{
				ChannelMask |= EMovieScene2DTransformChannel::Rotation;
				FUnrealMCPUtils::ReplaceFloatChannel(TransformSection->Rotation, Frames, Rotation, Interp);
			}
			WritePair(TransformSection->Scale[0], TransformSection->Scale[1], ScaleX, ScaleY, EMovieScene2DTransformChannel::Scale);
			WritePair(TransformSection->Shear[0], TransformSection->Shear[1], ShearX, ShearY, EMovieScene2DTransformChannel::Shear);
			if (TranslationX.Num() > 0)
			{
				const FUnrealMCPStatus XError = ApplyNestedTangents(TransformSection->Translation[0], Keys, TEXT("translation"), TEXT("x"));
				const FUnrealMCPStatus YError = XError.bOk ? ApplyNestedTangents(TransformSection->Translation[1], Keys, TEXT("translation"), TEXT("y")) : XError;
				if (!YError.bOk)
				{
					return YError;
				}
			}
			if (Rotation.Num() > 0)
			{
				const FUnrealMCPStatus RotationError = ApplyNestedTangents(TransformSection->Rotation, Keys, TEXT("rotation"), nullptr);
				if (!RotationError.bOk)
				{
					return RotationError;
				}
			}
			if (ScaleX.Num() > 0)
			{
				const FUnrealMCPStatus XError = ApplyNestedTangents(TransformSection->Scale[0], Keys, TEXT("scale"), TEXT("x"));
				const FUnrealMCPStatus YError = XError.bOk ? ApplyNestedTangents(TransformSection->Scale[1], Keys, TEXT("scale"), TEXT("y")) : XError;
				if (!YError.bOk)
				{
					return YError;
				}
			}
			if (ShearX.Num() > 0)
			{
				const FUnrealMCPStatus XError = ApplyNestedTangents(TransformSection->Shear[0], Keys, TEXT("shear"), TEXT("x"));
				const FUnrealMCPStatus YError = XError.bOk ? ApplyNestedTangents(TransformSection->Shear[1], Keys, TEXT("shear"), TEXT("y")) : XError;
				if (!YError.bOk)
				{
					return YError;
				}
			}
			if (Keys.Num() == 0)
			{
				ChannelMask = EMovieScene2DTransformChannel::AllTransform;
			}
			TransformSection->SetMask(FMovieScene2DTransformMask(ChannelMask));
		}
		else if (Kind == TrackKind::Margin)
		{
			UMovieSceneMarginSection* MarginSection = Cast<UMovieSceneMarginSection>(Section);
			if (!MarginSection)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("margin track has no section"));
			}
			TArray<float> Left, Top, Right, Bottom;
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				double LeftValue = 0.0;
				double TopValue = 0.0;
				double RightValue = 0.0;
				double BottomValue = 0.0;
				if (!Key.Object->TryGetNumberField(TEXT("left"), LeftValue)
					|| !Key.Object->TryGetNumberField(TEXT("top"), TopValue)
					|| !Key.Object->TryGetNumberField(TEXT("right"), RightValue)
					|| !Key.Object->TryGetNumberField(TEXT("bottom"), BottomValue))
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("margin key requires left, top, right, and bottom"));
				}
				Left.Add(static_cast<float>(LeftValue));
				Top.Add(static_cast<float>(TopValue));
				Right.Add(static_cast<float>(RightValue));
				Bottom.Add(static_cast<float>(BottomValue));
			}
			FUnrealMCPUtils::ReplaceFloatChannel(MarginSection->LeftCurve, Frames, Left, Interp);
			FUnrealMCPUtils::ReplaceFloatChannel(MarginSection->TopCurve, Frames, Top, Interp);
			FUnrealMCPUtils::ReplaceFloatChannel(MarginSection->RightCurve, Frames, Right, Interp);
			FUnrealMCPUtils::ReplaceFloatChannel(MarginSection->BottomCurve, Frames, Bottom, Interp);
			const FUnrealMCPStatus LeftTangent = ApplyComponentTangents(MarginSection->LeftCurve, Keys, TEXT("left"));
			const FUnrealMCPStatus TopTangent = LeftTangent.bOk ? ApplyComponentTangents(MarginSection->TopCurve, Keys, TEXT("top")) : LeftTangent;
			const FUnrealMCPStatus RightTangent = TopTangent.bOk ? ApplyComponentTangents(MarginSection->RightCurve, Keys, TEXT("right")) : TopTangent;
			const FUnrealMCPStatus BottomTangent = RightTangent.bOk ? ApplyComponentTangents(MarginSection->BottomCurve, Keys, TEXT("bottom")) : RightTangent;
			if (!BottomTangent.bOk)
			{
				return BottomTangent;
			}
		}
		else if (Kind == TrackKind::Vector)
		{
			UMovieSceneVectorSection* VectorSection = Cast<UMovieSceneVectorSection>(Section);
			const int32 ChannelCount = VectorSection ? VectorSection->GetChannelsUsed() : 0;
			if (!VectorSection || ChannelCount < 2 || ChannelCount > 4)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("vector track has no channels"));
			}
			FMovieSceneFloatChannel* Channels[4] = {};
			for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
			{
				Channels[ChannelIndex] = MutableFloatChannel(Section, ChannelIndex);
				if (!Channels[ChannelIndex])
				{
					return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("vector track has no channels"));
				}
			}
			const TCHAR* Fields[] = { TEXT("x"), TEXT("y"), TEXT("z"), TEXT("w") };
			TArray<float> Values[4];
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
				{
					double Value = 0.0;
					if (!Key.Object->TryGetNumberField(Fields[ChannelIndex], Value) || !FMath::IsFinite(Value))
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("vector key requires %s"), Fields[ChannelIndex]));
					}
					Values[ChannelIndex].Add(static_cast<float>(Value));
				}
			}
			for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
			{
				FUnrealMCPUtils::ReplaceFloatChannel(*Channels[ChannelIndex], Frames, Values[ChannelIndex], Interp);
				const FUnrealMCPStatus TangentError = ApplyComponentTangents(*Channels[ChannelIndex], Keys, Fields[ChannelIndex]);
				if (!TangentError.bOk)
				{
					return TangentError;
				}
			}
		}
		else if (Kind == TrackKind::Integer)
		{
			FMovieSceneIntegerChannel* Channel = Section->GetChannelProxy().GetChannel<FMovieSceneIntegerChannel>(0);
			if (!Channel)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("integer track has no channel"));
			}
			Channel->GetData().Reset();
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				double Number = 0.0;
				if (!Key.Object->TryGetNumberField(TEXT("value"), Number) || !FMath::IsFinite(Number)
					|| !FMath::IsNearlyEqual(Number, FMath::RoundToDouble(Number))
					|| Number < static_cast<double>(MIN_int32) || Number > static_cast<double>(MAX_int32))
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("integer key value must be an int32"));
				}
				Channel->GetData().AddKey(Key.Frame, static_cast<int32>(FMath::RoundToInt(Number)));
			}
		}
		else if (Kind == TrackKind::String)
		{
			FMovieSceneStringChannel* Channel = Section->GetChannelProxy().GetChannel<FMovieSceneStringChannel>(0);
			if (!Channel)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("string track has no channel"));
			}
			Channel->GetData().Reset();
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				FString Value;
				if (!Key.Object->TryGetStringField(TEXT("value"), Value))
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("string key value must be a string"));
				}
				Channel->GetData().AddKey(Key.Frame, Value);
			}
		}
		else if (Kind == TrackKind::Object)
		{
			UMovieSceneObjectPropertySection* ObjectSection = Cast<UMovieSceneObjectPropertySection>(Section);
			if (!ObjectSection)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("object track has no section"));
			}
			const UClass* PropertyClass = ObjectSection->ObjectChannel.GetPropertyClass();
			TArray<UObject*> Objects;
			Objects.Reserve(Keys.Num());
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				const TSharedPtr<FJsonValue> Value = Key.Object->TryGetField(TEXT("value"));
				if (!Value.IsValid())
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("object key value must be an object path or null"));
				}
				if (Value->IsNull())
				{
					Objects.Add(nullptr);
					continue;
				}
				FString ObjectPath;
				if (!Value->TryGetString(ObjectPath) || ObjectPath.IsEmpty())
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("object key value must be an object path or null"));
				}
				FString LoadError;
				UObject* Object = FUnrealMCPUtils::LoadAsset(ObjectPath, LoadError);
				if (!Object)
				{
					return FUnrealMCPStatus::Fail(TEXT("AssetNotFound"), LoadError.IsEmpty() ? FString::Printf(TEXT("Object was not found: %s"), *ObjectPath) : LoadError);
				}
				if (PropertyClass && !Object->IsA(PropertyClass))
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("Object '%s' is not a %s"), *ObjectPath, *PropertyClass->GetName()));
				}
				Objects.Add(Object);
			}
			ObjectSection->ObjectChannel.GetData().Reset();
			for (int32 Index = 0; Index < Keys.Num(); ++Index)
			{
				ObjectSection->ObjectChannel.GetData().AddKey(Keys[Index].Frame, FMovieSceneObjectPathChannelKeyValue(Objects[Index]));
			}
		}
		else if (Kind == TrackKind::Transform3D)
		{
			UMovieScene3DTransformSection* TransformSection = Cast<UMovieScene3DTransformSection>(Section);
			if (!TransformSection)
			{
				return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("transform3d track has no section"));
			}
			TransformSection->SetMask(FMovieSceneTransformMask(EMovieSceneTransformChannel::AllTransform));
			FMovieSceneFloatChannel* Channels[9] = {};
			for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
			{
				Channels[ChannelIndex] = MutableFloatChannel(TransformSection, ChannelIndex);
				if (!Channels[ChannelIndex])
				{
					return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("transform3d track has no channels"));
				}
			}
			TArray<float> Values[9];
			for (const FUnrealMCPTimedKey& Key : Keys)
			{
				const TSharedPtr<FJsonObject>* Location = nullptr;
				const TSharedPtr<FJsonObject>* Rotation = nullptr;
				const TSharedPtr<FJsonObject>* Scale = nullptr;
				double LocationX = 0.0;
				double LocationY = 0.0;
				double LocationZ = 0.0;
				double Roll = 0.0;
				double Pitch = 0.0;
				double Yaw = 0.0;
				double ScaleX = 0.0;
				double ScaleY = 0.0;
				double ScaleZ = 0.0;
				if (!Key.Object->TryGetObjectField(TEXT("location"), Location) || !Location || !Location->IsValid()
					|| !Key.Object->TryGetObjectField(TEXT("rotation"), Rotation) || !Rotation || !Rotation->IsValid()
					|| !Key.Object->TryGetObjectField(TEXT("scale"), Scale) || !Scale || !Scale->IsValid()
					|| !(*Location)->TryGetNumberField(TEXT("x"), LocationX) || !(*Location)->TryGetNumberField(TEXT("y"), LocationY) || !(*Location)->TryGetNumberField(TEXT("z"), LocationZ)
					|| !(*Rotation)->TryGetNumberField(TEXT("roll"), Roll) || !(*Rotation)->TryGetNumberField(TEXT("pitch"), Pitch) || !(*Rotation)->TryGetNumberField(TEXT("yaw"), Yaw)
					|| !(*Scale)->TryGetNumberField(TEXT("x"), ScaleX) || !(*Scale)->TryGetNumberField(TEXT("y"), ScaleY) || !(*Scale)->TryGetNumberField(TEXT("z"), ScaleZ))
				{
					return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("transform3d key requires location, rotation, and scale"));
				}
				const double Numbers[] = { LocationX, LocationY, LocationZ, Roll, Pitch, Yaw, ScaleX, ScaleY, ScaleZ };
				for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
				{
					if (!FMath::IsFinite(Numbers[ChannelIndex]))
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("transform3d key values must be finite"));
					}
					Values[ChannelIndex].Add(static_cast<float>(Numbers[ChannelIndex]));
				}
			}
			for (int32 ChannelIndex = 0; ChannelIndex < 9; ++ChannelIndex)
			{
				FUnrealMCPUtils::ReplaceFloatChannel(*Channels[ChannelIndex], Frames, Values[ChannelIndex], Interp);
			}
			const TCHAR* LocationFields[] = { TEXT("x"), TEXT("y"), TEXT("z") };
			const TCHAR* RotationFields[] = { TEXT("roll"), TEXT("pitch"), TEXT("yaw") };
			for (int32 ChannelIndex = 0; ChannelIndex < 3; ++ChannelIndex)
			{
				const FUnrealMCPStatus LocationError = ApplyNestedTangents(*Channels[ChannelIndex], Keys, TEXT("location"), LocationFields[ChannelIndex]);
				const FUnrealMCPStatus RotationError = LocationError.bOk ? ApplyNestedTangents(*Channels[ChannelIndex + 3], Keys, TEXT("rotation"), RotationFields[ChannelIndex]) : LocationError;
				const FUnrealMCPStatus ScaleError = RotationError.bOk ? ApplyNestedTangents(*Channels[ChannelIndex + 6], Keys, TEXT("scale"), LocationFields[ChannelIndex]) : RotationError;
				if (!ScaleError.bOk)
				{
					return ScaleError;
				}
			}
		}
		else
		{
			return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), TEXT("this track type cannot be edited"));
		}

		FUnrealMCPUtils::ExpandSection(Section, MovieScene, Frames);
		return FUnrealMCPStatus::Ok();
	}

	FUnrealMCPStatus ResolveTarget(UWidgetBlueprint* WidgetBlueprint, const TSharedPtr<FJsonObject>& Params, ResolvedTarget& OutTarget){
		const FString AnimationName = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
		const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
		const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
		OutTarget.bSlot = FUnrealMCPUtils::GetBoolParam(Params, TEXT("slot"), false);
		if (AnimationName.IsEmpty() || WidgetName.IsEmpty() || PropertyName.IsEmpty())
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("animation, widget, and property are required"));
		}

		OutTarget.Animation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, AnimationName);
		if (!OutTarget.Animation || !OutTarget.Animation->GetMovieScene())
		{
			return FUnrealMCPStatus::Fail(TEXT("AnimationNotFound"), FUnrealMCPUtils::WidgetAnimationNotFoundMessage(WidgetBlueprint, AnimationName));
		}
		OutTarget.MovieScene = OutTarget.Animation->GetMovieScene();
		const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
		if (!Lookup.Widget)
		{
			return FUnrealMCPStatus::Fail(*Lookup.Code, Lookup.Message);
		}
		OutTarget.Widget = Lookup.Widget;
		if (OutTarget.bSlot)
		{
			if (!OutTarget.Widget->Slot)
			{
				return FUnrealMCPStatus::Fail(TEXT("SlotNotFound"), FString::Printf(TEXT("Widget '%s' has no panel slot"), *WidgetName));
			}
			OutTarget.PropertyObject = OutTarget.Widget->Slot;
		}
		else
		{
			OutTarget.PropertyObject = OutTarget.Widget;
		}

		OutTarget.Property = OutTarget.PropertyObject->GetClass()->FindPropertyByName(*PropertyName);
		if (!OutTarget.Property)
		{
			return FUnrealMCPStatus::Fail(TEXT("PropertyNotFound"), FString::Printf(TEXT("Property '%s' was not found"), *PropertyName));
		}
		if (CastField<FTextProperty>(OutTarget.Property))
		{
			return FUnrealMCPStatus::Fail(TEXT("UnsupportedTrack"), FString::Printf(TEXT("Property '%s' is FText and cannot be animated"), *PropertyName));
		}
		FString TypeError;
		OutTarget.Type = TypeFromProperty(OutTarget.Property, TypeError);
		if (!OutTarget.Type.TrackClass)
		{
			return FUnrealMCPStatus::Fail(TEXT("UnsupportedProperty"), TypeError);
		}
		return FUnrealMCPStatus::Ok();
	}

	const TCHAR* MaterialParameterKindName(MaterialParameterKind Kind){
		switch (Kind)
		{
		case MaterialParameterKind::Scalar: return TEXT("scalar");
		case MaterialParameterKind::Bool: return TEXT("bool");
		case MaterialParameterKind::Vector: return TEXT("vector");
		case MaterialParameterKind::Color: return TEXT("color");
		default: return TEXT("");
		}
	}

	bool ParseMaterialParameterKind(const FString& Name, MaterialParameterKind& OutKind){
		if (Name == TEXT("scalar"))
		{
			OutKind = MaterialParameterKind::Scalar;
			return true;
		}
		if (Name == TEXT("bool"))
		{
			OutKind = MaterialParameterKind::Bool;
			return true;
		}
		if (Name == TEXT("vector"))
		{
			OutKind = MaterialParameterKind::Vector;
			return true;
		}
		if (Name == TEXT("color"))
		{
			OutKind = MaterialParameterKind::Color;
			return true;
		}
		return false;
	}

	bool ParseBrushPath(const FString& Property, TArray<FName>& OutPath){
		TArray<FString> Parts;
		Property.ParseIntoArray(Parts, TEXT("."), true);
		OutPath.Reset();
		for (const FString& Part : Parts)
		{
			if (!Part.IsEmpty())
			{
				OutPath.Add(*Part);
			}
		}
		return OutPath.Num() > 0;
	}

	FString BrushPathString(const TArray<FName>& Path){
		FString Result;
		for (const FName& Part : Path)
		{
			if (!Result.IsEmpty())
			{
				Result += TEXT(".");
			}
			Result += Part.ToString();
		}
		return Result;
	}

	FUnrealMCPStatus ResolveBrush(UWidget* Widget, const FString& Property, TArray<FName>& OutPath, UMaterialInterface*& OutMaterial){
		OutMaterial = nullptr;
		if (!ParseBrushPath(Property, OutPath))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("property is required"));
		}
		if (!Widget->GetClass()->FindPropertyByName(OutPath[0]))
		{
			return FUnrealMCPStatus::Fail(TEXT("PropertyNotFound"), FString::Printf(TEXT("Property '%s' was not found"), *OutPath[0].ToString()));
		}
		const FWidgetMaterialHandle Handle = WidgetMaterialTrackUtilities::GetMaterialHandle(Widget, OutPath);
		if (!Handle.IsValid())
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("Property '%s' is not a brush or font material"), *Property));
		}
		OutMaterial = Handle.GetMaterial();
		if (!OutMaterial)
		{
			return FUnrealMCPStatus::Fail(TEXT("MaterialNotFound"), FString::Printf(TEXT("Property '%s' has no material"), *Property));
		}
		return FUnrealMCPStatus::Ok();
	}

	bool MaterialHasParameter(const UMaterialInterface* Material, FName Name, MaterialParameterKind Kind){
		if (!Material)
		{
			return false;
		}
		TArray<FMaterialParameterInfo> Infos;
		TArray<FGuid> Ids;
		if (Kind == MaterialParameterKind::Scalar)
		{
			Material->GetAllScalarParameterInfo(Infos, Ids);
		}
		else if (Kind == MaterialParameterKind::Bool)
		{
			Material->GetAllStaticSwitchParameterInfo(Infos, Ids);
		}
		else
		{
			Material->GetAllVectorParameterInfo(Infos, Ids);
		}
		for (const FMaterialParameterInfo& Info : Infos)
		{
			if (Info.Name == Name)
			{
				return true;
			}
		}
		return false;
	}

	MaterialParameterKind FindMaterialParameterKind(const UMovieSceneParameterSection* Section, FName Name){
		if (!Section)
		{
			return MaterialParameterKind::None;
		}
		for (const FScalarParameterNameAndCurve& Item : Section->GetScalarParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return MaterialParameterKind::Scalar;
			}
		}
		for (const FBoolParameterNameAndCurve& Item : Section->GetBoolParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return MaterialParameterKind::Bool;
			}
		}
		for (const FVectorParameterNameAndCurves& Item : Section->GetVectorParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return MaterialParameterKind::Vector;
			}
		}
		for (const FColorParameterNameAndCurves& Item : Section->GetColorParameterNamesAndCurves())
		{
			if (Item.ParameterName == Name)
			{
				return MaterialParameterKind::Color;
			}
		}
		return MaterialParameterKind::None;
	}

	int32 CountMaterialParameters(const UMovieSceneParameterSection* Section){
		if (!Section)
		{
			return 0;
		}
		return Section->GetScalarParameterNamesAndCurves().Num()
			+ Section->GetBoolParameterNamesAndCurves().Num()
			+ Section->GetVectorParameterNamesAndCurves().Num()
			+ Section->GetColorParameterNamesAndCurves().Num();
	}

	TArray<FString> MaterialParameterNames(const UMovieSceneParameterSection* Section){
		TArray<FString> Names;
		if (!Section)
		{
			return Names;
		}
		for (const FScalarParameterNameAndCurve& Item : Section->GetScalarParameterNamesAndCurves())
		{
			Names.Add(Item.ParameterName.ToString());
		}
		for (const FBoolParameterNameAndCurve& Item : Section->GetBoolParameterNamesAndCurves())
		{
			Names.Add(Item.ParameterName.ToString());
		}
		for (const FVectorParameterNameAndCurves& Item : Section->GetVectorParameterNamesAndCurves())
		{
			Names.Add(Item.ParameterName.ToString());
		}
		for (const FColorParameterNameAndCurves& Item : Section->GetColorParameterNamesAndCurves())
		{
			Names.Add(Item.ParameterName.ToString());
		}
		return Names;
	}

	TArray<FString> TrackPropertyNames(UMovieScene* MovieScene, const FGuid& Guid){
		TArray<FString> Names;
		const FMovieSceneBinding* Binding = MovieScene ? MovieScene->FindBinding(Guid) : nullptr;
		if (!Binding)
		{
			return Names;
		}
		for (const UMovieSceneTrack* Track : Binding->GetTracks())
		{
			if (const UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track))
			{
				Names.Add(PropertyTrack->GetPropertyName().ToString());
			}
		}
		return Names;
	}

	FUnrealMCPResult ParameterNotFound(
		const FString& Parameter,
		const UMovieSceneParameterSection* Section){
		const TArray<FString> Names = MaterialParameterNames(Section);
		return FUnrealMCPResult::Error(
			TEXT("ParameterNotFound"),
			FString::Printf(TEXT("Parameter '%s' was not found"), *Parameter)
				+ FUnrealMCPUtils::SuggestNames(Names, Parameter),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("parameter"), Parameter, FUnrealMCPUtils::SuggestNameMatches(Names, Parameter)));
	}

	FUnrealMCPResult TrackNotFound(
		const FString& PropertyName,
		const TArray<FString>& Candidates){
		return FUnrealMCPResult::Error(
			TEXT("TrackNotFound"),
			FString::Printf(TEXT("Track '%s' was not found"), *PropertyName)
				+ FUnrealMCPUtils::SuggestNames(Candidates, PropertyName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("track"),
				PropertyName,
				FUnrealMCPUtils::SuggestNameMatches(Candidates, PropertyName)));
	}

	UMovieSceneWidgetMaterialTrack* FindMaterialTrack(UMovieScene* MovieScene, const FGuid& Guid, const TArray<FName>& Path){
		const FName TrackName = WidgetMaterialTrackUtilities::GetTrackNameFromPropertyNamePath(Path);
		return MovieScene->FindTrack<UMovieSceneWidgetMaterialTrack>(Guid, TrackName);
	}

	UMovieSceneParameterSection* MaterialSection(UMovieSceneWidgetMaterialTrack* Track, UMovieScene* MovieScene, bool bCreate){
		if (!Track)
		{
			return nullptr;
		}
		for (UMovieSceneSection* Section : Track->GetAllSections())
		{
			if (UMovieSceneParameterSection* ParameterSection = Cast<UMovieSceneParameterSection>(Section))
			{
				return ParameterSection;
			}
		}
		if (!bCreate)
		{
			return nullptr;
		}
		UMovieSceneSection* Created = Track->CreateNewSection();
		if (!Created)
		{
			return nullptr;
		}
		Created->SetRange(MovieScene->GetPlaybackRange());
		Track->AddSection(*Created);
		Track->SetSectionToKey(Created);
		return Cast<UMovieSceneParameterSection>(Created);
	}

	void RemoveMaterialBindingIfEmpty(UWidgetAnimation* Animation, UMovieScene* MovieScene, const FGuid& Guid, UMovieSceneTrack* Track){
		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		MovieScene->RemoveTrack(*Track);
		FUnrealMCPUtils::ReleaseToTransient(Track);
		FMovieSceneBinding* SceneBinding = MovieScene->FindBinding(Guid);
		if (!SceneBinding || SceneBinding->GetTracks().Num() == 0)
		{
			MovieScene->RemovePossessable(Guid);
			Animation->AnimationBindings.RemoveAll([&Guid](const FWidgetAnimationBinding& Item)
			{
				return Item.AnimationGuid == Guid;
			});
		}
	}

	TArray<TSharedPtr<FJsonValue>> MaterialKeysToJson(UMovieScene* MovieScene, UMovieSceneParameterSection* Section, FName Name, MaterialParameterKind Kind){
		TArray<TSharedPtr<FJsonValue>> Keys;
		if (!Section)
		{
			return Keys;
		}
		if (Kind == MaterialParameterKind::Scalar)
		{
			for (const FScalarParameterNameAndCurve& Item : Section->GetScalarParameterNamesAndCurves())
			{
				if (Item.ParameterName != Name)
				{
					continue;
				}
				const auto Data = Item.ParameterCurve.GetData();
				const auto Times = Data.GetTimes();
				const auto Values = Data.GetValues();
				for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
				{
					TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[Index]);
					Key->SetNumberField(TEXT("value"), Values[Index].Value);
					Key->SetNumberField(TEXT("arrive"), Values[Index].Tangent.ArriveTangent);
					Key->SetNumberField(TEXT("leave"), Values[Index].Tangent.LeaveTangent);
					Keys.Add(MakeShareable(new FJsonValueObject(Key)));
				}
			}
		}
		else if (Kind == MaterialParameterKind::Bool)
		{
			for (const FBoolParameterNameAndCurve& Item : Section->GetBoolParameterNamesAndCurves())
			{
				if (Item.ParameterName != Name)
				{
					continue;
				}
				const auto Data = Item.ParameterCurve.GetData();
				const auto Times = Data.GetTimes();
				const auto Values = Data.GetValues();
				for (int32 Index = 0; Index < Times.Num() && Index < Values.Num(); ++Index)
				{
					TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Times[Index]);
					Key->SetBoolField(TEXT("value"), Values[Index]);
					Keys.Add(MakeShareable(new FJsonValueObject(Key)));
				}
			}
		}
		else if (Kind == MaterialParameterKind::Vector || Kind == MaterialParameterKind::Color)
		{
			const int32 ChannelCount = Kind == MaterialParameterKind::Vector ? 3 : 4;
			const FMovieSceneFloatChannel* Channels[4] = {};
			bool bFound = false;
			if (Kind == MaterialParameterKind::Vector)
			{
				for (const FVectorParameterNameAndCurves& Item : Section->GetVectorParameterNamesAndCurves())
				{
					if (Item.ParameterName == Name)
					{
						Channels[0] = &Item.XCurve;
						Channels[1] = &Item.YCurve;
						Channels[2] = &Item.ZCurve;
						bFound = true;
						break;
					}
				}
			}
			else
			{
				for (const FColorParameterNameAndCurves& Item : Section->GetColorParameterNamesAndCurves())
				{
					if (Item.ParameterName == Name)
					{
						Channels[0] = &Item.RedCurve;
						Channels[1] = &Item.GreenCurve;
						Channels[2] = &Item.BlueCurve;
						Channels[3] = &Item.AlphaCurve;
						bFound = true;
						break;
					}
				}
			}
			if (!bFound)
			{
				return Keys;
			}
			TArray<FFrameNumber> Frames;
			for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
			{
				AppendFrames(*Channels[ChannelIndex], Frames);
			}
			Frames.Sort();
			const TCHAR* VectorFields[] = { TEXT("x"), TEXT("y"), TEXT("z") };
			const TCHAR* ColorFields[] = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
			for (FFrameNumber Frame : Frames)
			{
				float Values[4] = {};
				bool bComplete = true;
				for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
				{
					if (!FindChannelValue(*Channels[ChannelIndex], Frame, Values[ChannelIndex]))
					{
						bComplete = false;
						break;
					}
				}
				if (!bComplete)
				{
					continue;
				}
				TSharedPtr<FJsonObject> Key = FUnrealMCPUtils::MakeTimeKey(MovieScene, Frame);
				for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
				{
					Key->SetNumberField(Kind == MaterialParameterKind::Vector ? VectorFields[ChannelIndex] : ColorFields[ChannelIndex], Values[ChannelIndex]);
				}
				TSharedPtr<FJsonObject> Arrive = MakeShared<FJsonObject>();
				TSharedPtr<FJsonObject> Leave = MakeShared<FJsonObject>();
				for (int32 ChannelIndex = 0; ChannelIndex < ChannelCount; ++ChannelIndex)
				{
					PutFieldTangents(Arrive, Leave, Kind == MaterialParameterKind::Vector ? VectorFields[ChannelIndex] : ColorFields[ChannelIndex], *Channels[ChannelIndex], Frame);
				}
				Key->SetObjectField(TEXT("arrive"), Arrive);
				Key->SetObjectField(TEXT("leave"), Leave);
				Keys.Add(MakeShareable(new FJsonValueObject(Key)));
			}
		}
		return Keys;
	}

	FUnrealMCPStatus WriteMaterialKeys(UMovieSceneParameterSection* Section, FName Name, MaterialParameterKind Kind, const TArray<FUnrealMCPTimedKey>& Keys, EUnrealMCPKeyInterp Interp){
		const MaterialParameterKind Existing = FindMaterialParameterKind(Section, Name);
		if (Existing != MaterialParameterKind::None && Existing != Kind)
		{
			return FUnrealMCPStatus::Fail(
				TEXT("TrackTypeMismatch"),
				FString::Printf(TEXT("Parameter '%s' is %s and cannot store %s keys"), *Name.ToString(), MaterialParameterKindName(Existing), MaterialParameterKindName(Kind)));
		}
		FUnrealMCPUtils::PrepareTransactional(Section);
		TArray<FFrameNumber> Frames;
		Frames.Reserve(Keys.Num());
		for (const FUnrealMCPTimedKey& Key : Keys)
		{
			Frames.Add(Key.Frame);
		}
		if (Interp != EUnrealMCPKeyInterp::Cubic && KeysHaveTangents(Keys))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("arrive and leave tangents require cubic interpolation"));
		}
		if (Kind == MaterialParameterKind::Scalar)
		{
			if (Existing == MaterialParameterKind::None)
			{
				Section->AddScalarParameterKey(Name, 0, 0.0f);
			}
			for (FScalarParameterNameAndCurve& Item : Section->GetScalarParameterNamesAndCurves())
			{
				if (Item.ParameterName != Name)
				{
					continue;
				}
				TArray<float> Values;
				for (const FUnrealMCPTimedKey& Key : Keys)
				{
					double Value = 0.0;
					if (!Key.Object->TryGetNumberField(TEXT("value"), Value) || !FMath::IsFinite(Value))
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("scalar key value must be a finite number"));
					}
					Values.Add(static_cast<float>(Value));
				}
				FUnrealMCPUtils::ReplaceFloatChannel(Item.ParameterCurve, Frames, Values, Interp);
				const FUnrealMCPStatus TangentError = ApplyScalarTangents(Item.ParameterCurve, Keys);
				if (!TangentError.bOk)
				{
					return TangentError;
				}
				return FUnrealMCPStatus::Ok();
			}
		}
		else if (Kind == MaterialParameterKind::Bool)
		{
			if (Existing == MaterialParameterKind::None)
			{
				Section->AddBoolParameterKey(Name, 0, false);
			}
			for (FBoolParameterNameAndCurve& Item : Section->GetBoolParameterNamesAndCurves())
			{
				if (Item.ParameterName != Name)
				{
					continue;
				}
				Item.ParameterCurve.GetData().Reset();
				for (const FUnrealMCPTimedKey& Key : Keys)
				{
					bool Value = false;
					const FUnrealMCPStatus Error = ReadBoolValue(Key.Object, Value);
					if (!Error.bOk)
					{
						return Error;
					}
					Item.ParameterCurve.GetData().AddKey(Key.Frame, Value);
				}
				return FUnrealMCPStatus::Ok();
			}
		}
		else if (Kind == MaterialParameterKind::Vector)
		{
			if (Existing == MaterialParameterKind::None)
			{
				Section->AddVectorParameterKey(Name, 0, FVector::ZeroVector);
			}
			for (FVectorParameterNameAndCurves& Item : Section->GetVectorParameterNamesAndCurves())
			{
				if (Item.ParameterName != Name)
				{
					continue;
				}
				TArray<float> X;
				TArray<float> Y;
				TArray<float> Z;
				for (const FUnrealMCPTimedKey& Key : Keys)
				{
					double XValue = 0.0;
					double YValue = 0.0;
					double ZValue = 0.0;
					if (!Key.Object->TryGetNumberField(TEXT("x"), XValue) || !Key.Object->TryGetNumberField(TEXT("y"), YValue) || !Key.Object->TryGetNumberField(TEXT("z"), ZValue)
						|| !FMath::IsFinite(XValue) || !FMath::IsFinite(YValue) || !FMath::IsFinite(ZValue))
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("vector key requires finite x, y, and z"));
					}
					X.Add(static_cast<float>(XValue));
					Y.Add(static_cast<float>(YValue));
					Z.Add(static_cast<float>(ZValue));
				}
				FUnrealMCPUtils::ReplaceFloatChannel(Item.XCurve, Frames, X, Interp);
				FUnrealMCPUtils::ReplaceFloatChannel(Item.YCurve, Frames, Y, Interp);
				FUnrealMCPUtils::ReplaceFloatChannel(Item.ZCurve, Frames, Z, Interp);
				const FUnrealMCPStatus XError = ApplyComponentTangents(Item.XCurve, Keys, TEXT("x"));
				const FUnrealMCPStatus YError = XError.bOk ? ApplyComponentTangents(Item.YCurve, Keys, TEXT("y")) : XError;
				const FUnrealMCPStatus ZError = YError.bOk ? ApplyComponentTangents(Item.ZCurve, Keys, TEXT("z")) : YError;
				if (!ZError.bOk)
				{
					return ZError;
				}
				return FUnrealMCPStatus::Ok();
			}
		}
		else if (Kind == MaterialParameterKind::Color)
		{
			if (Existing == MaterialParameterKind::None)
			{
				Section->AddColorParameterKey(Name, 0, FLinearColor::White);
			}
			for (FColorParameterNameAndCurves& Item : Section->GetColorParameterNamesAndCurves())
			{
				if (Item.ParameterName != Name)
				{
					continue;
				}
				TArray<float> Red;
				TArray<float> Green;
				TArray<float> Blue;
				TArray<float> Alpha;
				for (const FUnrealMCPTimedKey& Key : Keys)
				{
					double R = 0.0;
					double G = 0.0;
					double B = 0.0;
					double A = 0.0;
					if (!Key.Object->TryGetNumberField(TEXT("r"), R) || !Key.Object->TryGetNumberField(TEXT("g"), G)
						|| !Key.Object->TryGetNumberField(TEXT("b"), B) || !Key.Object->TryGetNumberField(TEXT("a"), A))
					{
						return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("color key requires r, g, b, and a"));
					}
					Red.Add(static_cast<float>(R));
					Green.Add(static_cast<float>(G));
					Blue.Add(static_cast<float>(B));
					Alpha.Add(static_cast<float>(A));
				}
				FUnrealMCPUtils::ReplaceFloatChannel(Item.RedCurve, Frames, Red, Interp);
				FUnrealMCPUtils::ReplaceFloatChannel(Item.GreenCurve, Frames, Green, Interp);
				FUnrealMCPUtils::ReplaceFloatChannel(Item.BlueCurve, Frames, Blue, Interp);
				FUnrealMCPUtils::ReplaceFloatChannel(Item.AlphaCurve, Frames, Alpha, Interp);
				const TCHAR* ColorTangentFields[] = { TEXT("r"), TEXT("g"), TEXT("b"), TEXT("a") };
				FMovieSceneFloatChannel* ColorChannels[] = { &Item.RedCurve, &Item.GreenCurve, &Item.BlueCurve, &Item.AlphaCurve };
				for (int32 ChannelIndex = 0; ChannelIndex < 4; ++ChannelIndex)
				{
					const FUnrealMCPStatus TangentError = ApplyComponentTangents(*ColorChannels[ChannelIndex], Keys, ColorTangentFields[ChannelIndex]);
					if (!TangentError.bOk)
					{
						return TangentError;
					}
				}
				return FUnrealMCPStatus::Ok();
			}
		}
		return FUnrealMCPStatus::Fail(TEXT("CreateFailed"), FString::Printf(TEXT("Failed to edit parameter '%s'"), *Name.ToString()));
	}

	FUnrealMCPStatus ResolveMaterialRequest(
		UWidgetBlueprint* WidgetBlueprint,
		const TSharedPtr<FJsonObject>& Params,
		bool bRequireKind,
		UWidgetAnimation*& OutAnimation,
		UMovieScene*& OutMovieScene,
		UWidget*& OutWidget,
		TArray<FName>& OutPath,
		UMaterialInterface*& OutMaterial,
		FName& OutParameter,
		MaterialParameterKind& OutKind){
		const FString AnimationName = FUnrealMCPUtils::GetStringParam(Params, TEXT("animation"));
		const FString WidgetName = FUnrealMCPUtils::GetStringParam(Params, TEXT("widget"));
		const FString PropertyName = FUnrealMCPUtils::GetStringParam(Params, TEXT("property"));
		const FString ParameterName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter"));
		if (FUnrealMCPUtils::GetBoolParam(Params, TEXT("slot"), false))
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("material parameters are not slot properties"));
		}
		if (AnimationName.IsEmpty() || WidgetName.IsEmpty() || PropertyName.IsEmpty() || ParameterName.IsEmpty())
		{
			return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("animation, widget, property, and parameter are required"));
		}
		OutAnimation = FUnrealMCPUtils::FindWidgetAnimationByName(WidgetBlueprint, AnimationName);
		OutMovieScene = OutAnimation ? OutAnimation->GetMovieScene() : nullptr;
		if (!OutAnimation || !OutMovieScene)
		{
			return FUnrealMCPStatus::Fail(TEXT("AnimationNotFound"), FUnrealMCPUtils::WidgetAnimationNotFoundMessage(WidgetBlueprint, AnimationName));
		}
		const FUnrealMCPWidgetLookup Lookup = FUnrealMCPUtils::ResolveWidgetForWrite(WidgetBlueprint, WidgetName);
		if (!Lookup.Widget)
		{
			return FUnrealMCPStatus::Fail(*Lookup.Code, Lookup.Message);
		}
		OutWidget = Lookup.Widget;
		const FUnrealMCPStatus Brush = ResolveBrush(OutWidget, PropertyName, OutPath, OutMaterial);
		if (!Brush.bOk)
		{
			return Brush;
		}
		OutParameter = *ParameterName;
		OutKind = MaterialParameterKind::None;
		if (bRequireKind || (Params.IsValid() && Params->HasField(TEXT("parameter_type"))))
		{
			const FString KindName = FUnrealMCPUtils::GetStringParam(Params, TEXT("parameter_type"));
			if (!ParseMaterialParameterKind(KindName, OutKind))
			{
				return FUnrealMCPStatus::Fail(TEXT("InvalidRequest"), TEXT("parameter_type must be scalar, vector, color, or bool"));
			}
			if (!MaterialHasParameter(OutMaterial, OutParameter, OutKind))
			{
				return FUnrealMCPStatus::Fail(TEXT("ParameterNotFound"), FString::Printf(TEXT("Parameter '%s' was not found"), *ParameterName));
			}
		}
		return FUnrealMCPStatus::Ok();
	}

	const TCHAR* InfinityName(ERichCurveExtrapolation Extrapolation){
		switch (Extrapolation)
		{
		case RCCE_Linear: return TEXT("linear");
		case RCCE_Cycle: return TEXT("cycle");
		case RCCE_CycleWithOffset: return TEXT("cycle_with_offset");
		case RCCE_Oscillate: return TEXT("oscillate");
		case RCCE_None: return TEXT("none");
		case RCCE_Constant:
		default:
			return TEXT("constant");
		}
	}

	bool ParseInfinity(const FString& Name, ERichCurveExtrapolation& OutExtrapolation){
		if (Name == TEXT("constant"))
		{
			OutExtrapolation = RCCE_Constant;
			return true;
		}
		if (Name == TEXT("linear"))
		{
			OutExtrapolation = RCCE_Linear;
			return true;
		}
		if (Name == TEXT("cycle"))
		{
			OutExtrapolation = RCCE_Cycle;
			return true;
		}
		if (Name == TEXT("cycle_with_offset"))
		{
			OutExtrapolation = RCCE_CycleWithOffset;
			return true;
		}
		if (Name == TEXT("oscillate"))
		{
			OutExtrapolation = RCCE_Oscillate;
			return true;
		}
		if (Name == TEXT("none"))
		{
			OutExtrapolation = RCCE_None;
			return true;
		}
		return false;
	}

	bool KindHasInfinity(TrackKind Kind){
		switch (Kind)
		{
		case TrackKind::Float:
		case TrackKind::Color:
		case TrackKind::Transform:
		case TrackKind::Margin:
		case TrackKind::Vector:
		case TrackKind::Transform3D:
			return true;
		default:
			return false;
		}
	}

	void CollectSectionFloatChannels(UMovieSceneSection* Section, TArray<FMovieSceneFloatChannel*>& OutChannels){
		if (!Section)
		{
			return;
		}
		for (FMovieSceneFloatChannel* Channel : Section->GetChannelProxy().GetChannels<FMovieSceneFloatChannel>())
		{
			if (Channel)
			{
				OutChannels.Add(Channel);
			}
		}
	}

	void CollectMaterialFloatChannels(UMovieSceneParameterSection* Section, FName Name, MaterialParameterKind Kind, TArray<FMovieSceneFloatChannel*>& OutChannels){
		if (!Section)
		{
			return;
		}
		if (Kind == MaterialParameterKind::Scalar)
		{
			for (FScalarParameterNameAndCurve& Item : Section->GetScalarParameterNamesAndCurves())
			{
				if (Item.ParameterName == Name)
				{
					OutChannels.Add(&Item.ParameterCurve);
				}
			}
		}
		else if (Kind == MaterialParameterKind::Vector)
		{
			for (FVectorParameterNameAndCurves& Item : Section->GetVectorParameterNamesAndCurves())
			{
				if (Item.ParameterName == Name)
				{
					OutChannels.Add(&Item.XCurve);
					OutChannels.Add(&Item.YCurve);
					OutChannels.Add(&Item.ZCurve);
				}
			}
		}
		else if (Kind == MaterialParameterKind::Color)
		{
			for (FColorParameterNameAndCurves& Item : Section->GetColorParameterNamesAndCurves())
			{
				if (Item.ParameterName == Name)
				{
					OutChannels.Add(&Item.RedCurve);
					OutChannels.Add(&Item.GreenCurve);
					OutChannels.Add(&Item.BlueCurve);
					OutChannels.Add(&Item.AlphaCurve);
				}
			}
		}
	}

	void WriteInfinityFields(TSharedPtr<FJsonObject> Payload, const TArray<FMovieSceneFloatChannel*>& Channels){
		if (!Payload.IsValid() || Channels.Num() == 0 || !Channels[0])
		{
			return;
		}
		Payload->SetStringField(TEXT("pre"), InfinityName(Channels[0]->PreInfinityExtrap));
		Payload->SetStringField(TEXT("post"), InfinityName(Channels[0]->PostInfinityExtrap));
	}
}

void FUnrealMCPWidgetHandler::RetargetWidgetAnimations(UWidgetBlueprint* WidgetBlueprint, FName OldName, FName NewName) const
{
	if (!WidgetBlueprint || OldName == NewName)
	{
		return;
	}

	const FString OldString = OldName.ToString();
	const FString NewString = NewName.ToString();
	for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
	{
		if (!Animation)
		{
			continue;
		}
		UMovieScene* MovieScene = Animation->GetMovieScene();
		bool bTouch = false;
		for (const FWidgetAnimationBinding& Binding : Animation->AnimationBindings)
		{
			if (Binding.WidgetName == OldName || Binding.SlotWidgetName == OldName)
			{
				bTouch = true;
				break;
			}
		}
		if (!bTouch && MovieScene)
		{
			for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
			{
				if (MovieScene->GetPossessable(Index).GetName() == OldString)
				{
					bTouch = true;
					break;
				}
			}
		}
		if (!bTouch)
		{
			continue;
		}

		FUnrealMCPUtils::PrepareTransactional(Animation);
		FUnrealMCPUtils::PrepareTransactional(MovieScene);
		for (FWidgetAnimationBinding& Binding : Animation->AnimationBindings)
		{
			if (Binding.WidgetName == OldName)
			{
				Binding.WidgetName = NewName;
			}
			if (Binding.SlotWidgetName == OldName)
			{
				Binding.SlotWidgetName = NewName;
			}
		}
		if (!MovieScene)
		{
			continue;
		}
		for (int32 Index = 0; Index < MovieScene->GetPossessableCount(); ++Index)
		{
			FMovieScenePossessable& Possessable = MovieScene->GetPossessable(Index);
			if (Possessable.GetName() == OldString)
			{
				Possessable.SetName(NewString);
				MovieScene->SetObjectDisplayName(Possessable.GetGuid(), FText::FromString(NewString));
			}
		}
	}
}

void FUnrealMCPWidgetHandler::RemoveWidgetFromAnimations(UWidgetBlueprint* WidgetBlueprint, const TArray<FName>& WidgetNames) const
{
	if (!WidgetBlueprint || WidgetNames.Num() == 0)
	{
		return;
	}

	const TSet<FName> Names(WidgetNames);
	for (UWidgetAnimation* Animation : WidgetBlueprint->Animations)
	{
		if (!Animation)
		{
			continue;
		}
		TArray<FGuid> Guids;
		for (int32 Index = Animation->AnimationBindings.Num() - 1; Index >= 0; --Index)
		{
			if (Names.Contains(Animation->AnimationBindings[Index].WidgetName))
			{
				Guids.Add(Animation->AnimationBindings[Index].AnimationGuid);
				Animation->AnimationBindings.RemoveAt(Index);
			}
		}
		if (Guids.Num() == 0)
		{
			continue;
		}
		FUnrealMCPUtils::PrepareTransactional(Animation);
		if (UMovieScene* MovieScene = Animation->GetMovieScene())
		{
			for (const FGuid& Guid : Guids)
			{
				_WidgetHandler::DiscardPossessable(MovieScene, Guid);
			}
		}
	}
}





