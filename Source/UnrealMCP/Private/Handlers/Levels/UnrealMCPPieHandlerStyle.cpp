#include "Handlers/Levels/UnrealMCPPieHandlerShared.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/Slider.h"
#include "Components/TextBlock.h"
#include "Engine/Font.h"
#include "Engine/Texture.h"
#include "Framework/Text/TextLayout.h"
#include "Materials/MaterialInterface.h"
#include "Styling/SlateBrush.h"
#include "Utils/UnrealMCPUtils.h"
#include "Widgets/Notifications/SProgressBar.h"

namespace _PieHandler
{
	enum class ERuntimeStyleKind
	{
		None,
		Image,
		Text,
		Button,
		Progress,
		Border,
		Slider,
		ScrollBox
	};

	ERuntimeStyleKind DetectStyleKind(UWidget* Widget)
	{
		if (Cast<UImage>(Widget)) return ERuntimeStyleKind::Image;
		if (Cast<UTextBlock>(Widget)) return ERuntimeStyleKind::Text;
		if (Cast<UButton>(Widget)) return ERuntimeStyleKind::Button;
		if (Cast<UProgressBar>(Widget)) return ERuntimeStyleKind::Progress;
		if (Cast<UBorder>(Widget)) return ERuntimeStyleKind::Border;
		if (Cast<USlider>(Widget)) return ERuntimeStyleKind::Slider;
		if (Cast<UScrollBox>(Widget)) return ERuntimeStyleKind::ScrollBox;
		return ERuntimeStyleKind::None;
	}

	FString StyleKindName(ERuntimeStyleKind Kind)
	{
		switch (Kind)
		{
		case ERuntimeStyleKind::Image: return TEXT("image");
		case ERuntimeStyleKind::Text: return TEXT("text");
		case ERuntimeStyleKind::Button: return TEXT("button");
		case ERuntimeStyleKind::Progress: return TEXT("progress");
		case ERuntimeStyleKind::Border: return TEXT("border");
		case ERuntimeStyleKind::Slider: return TEXT("slider");
		case ERuntimeStyleKind::ScrollBox: return TEXT("scroll_box");
		default: return TEXT("");
		}
	}

	bool ParseStyleKind(const FString& Name, ERuntimeStyleKind& OutKind)
	{
		const FString Lower = Name.ToLower();
		if (Lower == TEXT("image")) OutKind = ERuntimeStyleKind::Image;
		else if (Lower == TEXT("text")) OutKind = ERuntimeStyleKind::Text;
		else if (Lower == TEXT("button")) OutKind = ERuntimeStyleKind::Button;
		else if (Lower == TEXT("progress")) OutKind = ERuntimeStyleKind::Progress;
		else if (Lower == TEXT("border")) OutKind = ERuntimeStyleKind::Border;
		else if (Lower == TEXT("slider")) OutKind = ERuntimeStyleKind::Slider;
		else if (Lower == TEXT("scroll_box") || Lower == TEXT("scrollbox")) OutKind = ERuntimeStyleKind::ScrollBox;
		else return false;
		return true;
	}

	TSet<FString> AllowedStyleKeys(ERuntimeStyleKind Kind)
	{
		TSet<FString> Allowed = {TEXT("kind")};
		switch (Kind)
		{
		case ERuntimeStyleKind::Image:
			Allowed.Append({
				TEXT("texture"), TEXT("material"), TEXT("tint"), TEXT("draw_as"),
				TEXT("margin"), TEXT("image_size"), TEXT("color_and_opacity"), TEXT("opacity")});
			break;
		case ERuntimeStyleKind::Text:
			Allowed.Append({
				TEXT("font"), TEXT("typeface"), TEXT("font_size"), TEXT("color"),
				TEXT("shadow_color"), TEXT("shadow_offset"), TEXT("justification"),
				TEXT("outline_color"), TEXT("outline_size"), TEXT("letter_spacing"),
				TEXT("strike_texture"), TEXT("strike_color"), TEXT("auto_wrap"),
				TEXT("min_desired_width")});
			break;
		case ERuntimeStyleKind::Button:
			Allowed.Append({
				TEXT("texture"), TEXT("material"), TEXT("tint"), TEXT("draw_as"),
				TEXT("margin"), TEXT("image_size"), TEXT("state"), TEXT("color_and_opacity"),
				TEXT("background_color")});
			break;
		case ERuntimeStyleKind::Progress:
			Allowed.Append({
				TEXT("percent"), TEXT("fill_color"), TEXT("is_marquee"),
				TEXT("background_texture"), TEXT("fill_texture"), TEXT("bar_fill_type"),
				TEXT("border_padding")});
			break;
		case ERuntimeStyleKind::Border:
			Allowed.Append({
				TEXT("texture"), TEXT("material"), TEXT("tint"), TEXT("draw_as"),
				TEXT("margin"), TEXT("image_size"), TEXT("padding"),
				TEXT("horizontal_alignment"), TEXT("vertical_alignment")});
			break;
		case ERuntimeStyleKind::Slider:
			Allowed.Append({TEXT("bar_color"), TEXT("handle_color")});
			break;
		case ERuntimeStyleKind::ScrollBox:
			Allowed.Append({
				TEXT("scroll_bar_visibility"), TEXT("always_show_scrollbar"),
				TEXT("scrollbar_thickness")});
			break;
		default:
			break;
		}
		return Allowed;
	}

	bool Fail(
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

	bool ReadColor(const TSharedPtr<FJsonValue>& Value, FLinearColor& OutColor, FString& OutError)
	{
		if (!Value.IsValid())
		{
			OutError = TEXT("color value is missing");
			return false;
		}
		if (Value->Type == EJson::Array)
		{
			const TArray<TSharedPtr<FJsonValue>>& Array = Value->AsArray();
			if (Array.Num() < 3 || Array.Num() > 4)
			{
				OutError = TEXT("color arrays must have 3 or 4 numbers");
				return false;
			}
			float Components[4] = {1.0f, 1.0f, 1.0f, 1.0f};
			for (int32 Index = 0; Index < 4; ++Index)
			{
				const double Component = Index < Array.Num() ? Array[Index]->AsNumber() : 1.0;
				if (!FMath::IsFinite(Component))
				{
					OutError = TEXT("color components must be finite numbers");
					return false;
				}
				Components[Index] = static_cast<float>(Component);
			}
			OutColor = FLinearColor(Components[0], Components[1], Components[2], Components[3]);
			return true;
		}
		if (Value->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> Object = Value->AsObject();
			double R = 1.0, G = 1.0, B = 1.0, A = 1.0;
			Object->TryGetNumberField(TEXT("r"), R);
			Object->TryGetNumberField(TEXT("g"), G);
			Object->TryGetNumberField(TEXT("b"), B);
			Object->TryGetNumberField(TEXT("a"), A);
			if (!FMath::IsFinite(R) || !FMath::IsFinite(G) || !FMath::IsFinite(B) || !FMath::IsFinite(A))
			{
				OutError = TEXT("color components must be finite numbers");
				return false;
			}
			OutColor = FLinearColor(
				static_cast<float>(R), static_cast<float>(G), static_cast<float>(B), static_cast<float>(A));
			return true;
		}
		OutError = TEXT("color must be {r,g,b,a} or [r,g,b,a]");
		return false;
	}

	bool ReadVector2(const TSharedPtr<FJsonValue>& Value, FVector2D& Out, FString& OutError)
	{
		if (!Value.IsValid())
		{
			OutError = TEXT("vector value is missing");
			return false;
		}
		if (Value->Type == EJson::Array)
		{
			const TArray<TSharedPtr<FJsonValue>>& Array = Value->AsArray();
			if (Array.Num() != 2)
			{
				OutError = TEXT("vector arrays must have 2 numbers");
				return false;
			}
			Out = FVector2D(Array[0]->AsNumber(), Array[1]->AsNumber());
			return FMath::IsFinite(Out.X) && FMath::IsFinite(Out.Y);
		}
		if (Value->Type == EJson::Object)
		{
			const TSharedPtr<FJsonObject> Object = Value->AsObject();
			double X = 0.0, Y = 0.0;
			Object->TryGetNumberField(TEXT("x"), X);
			Object->TryGetNumberField(TEXT("y"), Y);
			Out = FVector2D(X, Y);
			return FMath::IsFinite(Out.X) && FMath::IsFinite(Out.Y);
		}
		OutError = TEXT("vector must be {x,y} or [x,y]");
		return false;
	}

	bool ReadMargin(const TSharedPtr<FJsonValue>& Value, FMargin& Out, FString& OutError)
	{
		if (!Value.IsValid() || Value->Type != EJson::Object)
		{
			OutError = TEXT("margin must be an object");
			return false;
		}
		const TSharedPtr<FJsonObject> Object = Value->AsObject();
		double Left = 0.0, Top = 0.0, Right = 0.0, Bottom = 0.0;
		Object->TryGetNumberField(TEXT("left"), Left);
		Object->TryGetNumberField(TEXT("top"), Top);
		Object->TryGetNumberField(TEXT("right"), Right);
		Object->TryGetNumberField(TEXT("bottom"), Bottom);
		Out = FMargin(Left, Top, Right, Bottom);
		return true;
	}

	bool ParseDrawAs(const FString& Value, ESlateBrushDrawType::Type& Out)
	{
		const FString Lower = Value.ToLower();
		if (Lower == TEXT("image")) Out = ESlateBrushDrawType::Image;
		else if (Lower == TEXT("box")) Out = ESlateBrushDrawType::Box;
		else if (Lower == TEXT("border")) Out = ESlateBrushDrawType::Border;
		else if (Lower == TEXT("none") || Lower == TEXT("no_draw")) Out = ESlateBrushDrawType::NoDrawType;
		else return false;
		return true;
	}

	bool ApplyBrushFields(
		const TSharedPtr<FJsonObject>& Style,
		FSlateBrush& Brush,
		TArray<TSharedPtr<FJsonValue>>& Applied,
		FString& OutCode,
		FString& OutMessage,
		TSharedPtr<FJsonObject>& OutDetails)
	{
		bool bChanged = false;
		if (Style->HasField(TEXT("texture")))
		{
			const FString Path = FUnrealMCPUtils::GetStringParam(Style, TEXT("texture"));
			FString LoadError;
			UTexture* Texture = Cast<UTexture>(FUnrealMCPUtils::LoadAsset(Path, LoadError));
			if (!Texture)
			{
				return Fail(TEXT("TextureNotFound"), LoadError.IsEmpty() ? TEXT("texture was not found") : LoadError, nullptr, OutCode, OutMessage, OutDetails);
			}
			Brush.SetResourceObject(Texture);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("texture")));
			bChanged = true;
		}
		if (Style->HasField(TEXT("material")))
		{
			const FString Path = FUnrealMCPUtils::GetStringParam(Style, TEXT("material"));
			FString LoadError;
			UMaterialInterface* Material =
				Cast<UMaterialInterface>(FUnrealMCPUtils::LoadAsset(Path, LoadError));
			if (!Material)
			{
				return Fail(TEXT("MaterialNotFound"), LoadError.IsEmpty() ? TEXT("material was not found") : LoadError, nullptr, OutCode, OutMessage, OutDetails);
			}
			Brush.SetResourceObject(Material);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("material")));
			bChanged = true;
		}
		if (Style->HasField(TEXT("tint")))
		{
			FLinearColor Color;
			FString ColorError;
			if (!ReadColor(Style->TryGetField(TEXT("tint")), Color, ColorError))
			{
				return Fail(TEXT("InvalidRequest"), ColorError, nullptr, OutCode, OutMessage, OutDetails);
			}
			Brush.TintColor = FSlateColor(Color);
			Applied.Add(MakeShared<FJsonValueString>(TEXT("tint")));
			bChanged = true;
		}
		if (Style->HasField(TEXT("draw_as")))
		{
			ESlateBrushDrawType::Type DrawAs = ESlateBrushDrawType::Image;
			if (!ParseDrawAs(FUnrealMCPUtils::GetStringParam(Style, TEXT("draw_as")), DrawAs))
			{
				return Fail(TEXT("InvalidRequest"), TEXT("draw_as must be image, box, border, or none"), nullptr, OutCode, OutMessage, OutDetails);
			}
			Brush.DrawAs = DrawAs;
			Applied.Add(MakeShared<FJsonValueString>(TEXT("draw_as")));
			bChanged = true;
		}
		if (Style->HasField(TEXT("margin")))
		{
			FMargin Margin;
			FString MarginError;
			if (!ReadMargin(Style->TryGetField(TEXT("margin")), Margin, MarginError))
			{
				return Fail(TEXT("InvalidRequest"), MarginError, nullptr, OutCode, OutMessage, OutDetails);
			}
			Brush.Margin = Margin;
			Applied.Add(MakeShared<FJsonValueString>(TEXT("margin")));
			bChanged = true;
		}
		if (Style->HasField(TEXT("image_size")))
		{
			FVector2D Size;
			FString SizeError;
			if (!ReadVector2(Style->TryGetField(TEXT("image_size")), Size, SizeError))
			{
				return Fail(TEXT("InvalidRequest"), SizeError, nullptr, OutCode, OutMessage, OutDetails);
			}
			Brush.ImageSize = Size;
			Applied.Add(MakeShared<FJsonValueString>(TEXT("image_size")));
			bChanged = true;
		}
		return bChanged;
	}

	FString ResourcePath(const FSlateBrush& Brush)
	{
		const UObject* Resource = Brush.GetResourceObject();
		return Resource ? Resource->GetPathName() : FString();
	}

	bool ParseJustification(const FString& Value, ETextJustify::Type& Out)
	{
		const FString Lower = Value.ToLower();
		if (Lower == TEXT("left")) Out = ETextJustify::Left;
		else if (Lower == TEXT("center")) Out = ETextJustify::Center;
		else if (Lower == TEXT("right")) Out = ETextJustify::Right;
		else return false;
		return true;
	}

	bool ParseHAlign(const FString& Value, EHorizontalAlignment& Out)
	{
		const FString Lower = Value.ToLower();
		if (Lower == TEXT("fill")) Out = HAlign_Fill;
		else if (Lower == TEXT("left")) Out = HAlign_Left;
		else if (Lower == TEXT("center")) Out = HAlign_Center;
		else if (Lower == TEXT("right")) Out = HAlign_Right;
		else return false;
		return true;
	}

	bool ParseVAlign(const FString& Value, EVerticalAlignment& Out)
	{
		const FString Lower = Value.ToLower();
		if (Lower == TEXT("fill")) Out = VAlign_Fill;
		else if (Lower == TEXT("top")) Out = VAlign_Top;
		else if (Lower == TEXT("center")) Out = VAlign_Center;
		else if (Lower == TEXT("bottom")) Out = VAlign_Bottom;
		else return false;
		return true;
	}

	bool ParseProgressFill(const FString& Value, EProgressBarFillType::Type& Out)
	{
		const FString Lower = Value.ToLower();
		if (Lower == TEXT("left_to_right")) Out = EProgressBarFillType::LeftToRight;
		else if (Lower == TEXT("right_to_left")) Out = EProgressBarFillType::RightToLeft;
		else if (Lower == TEXT("fill_from_center")) Out = EProgressBarFillType::FillFromCenter;
		else if (Lower == TEXT("top_to_bottom")) Out = EProgressBarFillType::TopToBottom;
		else if (Lower == TEXT("bottom_to_top")) Out = EProgressBarFillType::BottomToTop;
		else return false;
		return true;
	}

	bool ApplyRuntimeStyle(
		UWidget* Target,
		const TSharedPtr<FJsonObject>& Style,
		TSharedPtr<FJsonObject>& OutReadback,
		TArray<TSharedPtr<FJsonValue>>& OutApplied,
		FString& OutCode,
		FString& OutMessage,
		TSharedPtr<FJsonObject>& OutDetails)
	{
		OutReadback = MakeShared<FJsonObject>();
		if (!Target || !Style.IsValid())
		{
			return Fail(TEXT("InvalidRequest"), TEXT("style must be an object"), nullptr, OutCode, OutMessage, OutDetails);
		}
		ERuntimeStyleKind Detected = DetectStyleKind(Target);
		ERuntimeStyleKind Kind = Detected;
		if (Style->HasField(TEXT("kind")))
		{
			if (!ParseStyleKind(FUnrealMCPUtils::GetStringParam(Style, TEXT("kind")), Kind))
			{
				return Fail(TEXT("InvalidRequest"), TEXT("style.kind must be image, text, button, progress, border, slider, or scroll_box"), nullptr, OutCode, OutMessage, OutDetails);
			}
		}
		if (Kind == ERuntimeStyleKind::None || Kind != Detected)
		{
			TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
			Details->SetStringField(TEXT("parameter"), TEXT("style.kind"));
			Details->SetStringField(TEXT("widget"), Target->GetName());
			Details->SetStringField(TEXT("widget_class"), Target->GetClass() ? Target->GetClass()->GetName() : FString());
			Details->SetStringField(TEXT("detected_kind"), StyleKindName(Detected));
			TArray<TSharedPtr<FJsonValue>> AllowedKinds;
			if (Detected != ERuntimeStyleKind::None)
			{
				AllowedKinds.Add(MakeShared<FJsonValueString>(StyleKindName(Detected)));
			}
			Details->SetArrayField(TEXT("allowed_kinds"), AllowedKinds);
			return Fail(TEXT("NotSupportedForWidget"), TEXT("style.kind does not match this widget"), Details, OutCode, OutMessage, OutDetails);
		}
		const TSet<FString> Allowed = AllowedStyleKeys(Kind);
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Style->Values)
		{
			if (!Allowed.Contains(Pair.Key))
			{
				TSharedPtr<FJsonObject> Details = MakeShared<FJsonObject>();
				Details->SetStringField(TEXT("parameter"), Pair.Key);
				TArray<TSharedPtr<FJsonValue>> Values;
				for (const FString& Key : Allowed)
				{
					Values.Add(MakeShared<FJsonValueString>(Key));
				}
				Details->SetArrayField(TEXT("allowed"), Values);
				return Fail(TEXT("InvalidRequest"), FString::Printf(TEXT("'%s' is not supported by style kind=%s"), *Pair.Key, *StyleKindName(Kind)), Details, OutCode, OutMessage, OutDetails);
			}
		}

		auto AddApplied = [&OutApplied, &OutReadback](const TCHAR* Key)
		{
			OutApplied.Add(MakeShared<FJsonValueString>(Key));
			OutReadback->SetBoolField(Key, true);
		};
		FString Error;
		switch (Kind)
		{
		case ERuntimeStyleKind::Image:
		{
			UImage* Image = Cast<UImage>(Target);
			FSlateBrush Brush = Image->Brush;
			if (ApplyBrushFields(Style, Brush, OutApplied, OutCode, OutMessage, OutDetails))
			{
				Image->SetBrush(Brush);
			}
			if (Style->HasField(TEXT("color_and_opacity")))
			{
				FLinearColor Color;
				if (!ReadColor(Style->TryGetField(TEXT("color_and_opacity")), Color, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Image->SetColorAndOpacity(Color);
				AddApplied(TEXT("color_and_opacity"));
			}
			if (Style->HasField(TEXT("opacity")))
			{
				double Opacity = 1.0;
				if (!Style->TryGetNumberField(TEXT("opacity"), Opacity) || !FMath::IsFinite(Opacity))
				{
					return Fail(TEXT("InvalidRequest"), TEXT("opacity must be a finite number"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Image->SetOpacity(static_cast<float>(Opacity));
				AddApplied(TEXT("opacity"));
			}
			OutReadback->SetStringField(TEXT("resource"), ResourcePath(Image->Brush));
			OutReadback->SetObjectField(TEXT("color_and_opacity"), FUnrealMCPUtils::ColorToJson(Image->ColorAndOpacity));
			break;
		}
		case ERuntimeStyleKind::Text:
		{
			UTextBlock* Text = Cast<UTextBlock>(Target);
			FSlateFontInfo Font = Text->Font;
			bool bFontChanged = false;
			if (Style->HasField(TEXT("font")))
			{
				const FString Path = FUnrealMCPUtils::GetStringParam(Style, TEXT("font"));
				FString LoadError;
				UFont* FontObject = Cast<UFont>(FUnrealMCPUtils::LoadAsset(Path, LoadError));
				if (!FontObject)
				{
					return Fail(TEXT("FontNotFound"), LoadError.IsEmpty() ? TEXT("font was not found") : LoadError, nullptr, OutCode, OutMessage, OutDetails);
				}
				Font.FontObject = FontObject;
				bFontChanged = true;
				OutApplied.Add(MakeShared<FJsonValueString>(TEXT("font")));
			}
			if (Style->HasField(TEXT("typeface")))
			{
				Font.TypefaceFontName = FName(*FUnrealMCPUtils::GetStringParam(Style, TEXT("typeface")));
				bFontChanged = true;
				OutApplied.Add(MakeShared<FJsonValueString>(TEXT("typeface")));
			}
			if (Style->HasField(TEXT("font_size")))
			{
				double Size = 0.0;
				if (!Style->TryGetNumberField(TEXT("font_size"), Size)
					|| Size <= 0.0 || Size != FMath::TruncToDouble(Size) || Size > MAX_int32)
				{
					return Fail(TEXT("InvalidRequest"), TEXT("font_size must be a positive integer"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Font.Size = static_cast<int32>(Size);
				bFontChanged = true;
				OutApplied.Add(MakeShared<FJsonValueString>(TEXT("font_size")));
			}
			if (Style->HasField(TEXT("outline_size")))
			{
				double Size = 0.0;
				if (!Style->TryGetNumberField(TEXT("outline_size"), Size)
					|| Size < 0.0 || Size != FMath::TruncToDouble(Size) || Size > MAX_int32)
				{
					return Fail(TEXT("InvalidRequest"), TEXT("outline_size must be a non-negative integer"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Font.OutlineSettings.OutlineSize = static_cast<int32>(Size);
				bFontChanged = true;
				OutApplied.Add(MakeShared<FJsonValueString>(TEXT("outline_size")));
			}
			if (Style->HasField(TEXT("outline_color")))
			{
				FLinearColor Color;
				if (!ReadColor(Style->TryGetField(TEXT("outline_color")), Color, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Font.OutlineSettings.OutlineColor = Color;
				bFontChanged = true;
				OutApplied.Add(MakeShared<FJsonValueString>(TEXT("outline_color")));
			}
			if (Style->HasField(TEXT("letter_spacing")))
			{
				double Spacing = 0.0;
				if (!Style->TryGetNumberField(TEXT("letter_spacing"), Spacing)
					|| Spacing != FMath::TruncToDouble(Spacing) || FMath::Abs(Spacing) > MAX_int32)
				{
					return Fail(TEXT("InvalidRequest"), TEXT("letter_spacing must be an integer"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Font.LetterSpacing = static_cast<int32>(Spacing);
				bFontChanged = true;
				OutApplied.Add(MakeShared<FJsonValueString>(TEXT("letter_spacing")));
			}
			if (bFontChanged)
			{
				Text->SetFont(Font);
			}
			if (Style->HasField(TEXT("color")))
			{
				FLinearColor Color;
				if (!ReadColor(Style->TryGetField(TEXT("color")), Color, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Text->SetColorAndOpacity(FSlateColor(Color));
				AddApplied(TEXT("color"));
			}
			if (Style->HasField(TEXT("shadow_color")))
			{
				FLinearColor Color;
				if (!ReadColor(Style->TryGetField(TEXT("shadow_color")), Color, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Text->SetShadowColorAndOpacity(Color);
				AddApplied(TEXT("shadow_color"));
			}
			if (Style->HasField(TEXT("shadow_offset")))
			{
				FVector2D Offset;
				if (!ReadVector2(Style->TryGetField(TEXT("shadow_offset")), Offset, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Text->SetShadowOffset(Offset);
				AddApplied(TEXT("shadow_offset"));
			}
			if (Style->HasField(TEXT("justification")))
			{
				ETextJustify::Type Justification = ETextJustify::Left;
				if (!ParseJustification(FUnrealMCPUtils::GetStringParam(Style, TEXT("justification")), Justification))
				{
					return Fail(TEXT("InvalidRequest"), TEXT("justification must be left, center, or right"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Text->SetJustification(Justification);
				AddApplied(TEXT("justification"));
			}
			if (Style->HasField(TEXT("strike_texture")) || Style->HasField(TEXT("strike_color")))
			{
				FSlateBrush Strike = Text->StrikeBrush;
				if (Style->HasField(TEXT("strike_texture")))
				{
					const FString Path = FUnrealMCPUtils::GetStringParam(Style, TEXT("strike_texture"));
					FString LoadError;
					UTexture* Texture = Cast<UTexture>(FUnrealMCPUtils::LoadAsset(Path, LoadError));
					if (!Texture)
					{
						return Fail(TEXT("TextureNotFound"), LoadError.IsEmpty() ? TEXT("strike_texture was not found") : LoadError, nullptr, OutCode, OutMessage, OutDetails);
					}
					Strike.SetResourceObject(Texture);
					OutApplied.Add(MakeShared<FJsonValueString>(TEXT("strike_texture")));
				}
				if (Style->HasField(TEXT("strike_color")))
				{
					FLinearColor Color;
					if (!ReadColor(Style->TryGetField(TEXT("strike_color")), Color, Error))
					{
						return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
					}
					Strike.TintColor = FSlateColor(Color);
					OutApplied.Add(MakeShared<FJsonValueString>(TEXT("strike_color")));
				}
				Text->SetStrikeBrush(Strike);
			}
			if (Style->HasField(TEXT("auto_wrap")))
			{
				bool bWrap = false;
				if (!Style->TryGetBoolField(TEXT("auto_wrap"), bWrap))
				{
					return Fail(TEXT("InvalidRequest"), TEXT("auto_wrap must be a bool"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Text->SetAutoWrapText(bWrap);
				AddApplied(TEXT("auto_wrap"));
			}
			if (Style->HasField(TEXT("min_desired_width")))
			{
				double Width = 0.0;
				if (!Style->TryGetNumberField(TEXT("min_desired_width"), Width) || !FMath::IsFinite(Width))
				{
					return Fail(TEXT("InvalidRequest"), TEXT("min_desired_width must be finite"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Text->SetMinDesiredWidth(static_cast<float>(Width));
				AddApplied(TEXT("min_desired_width"));
			}
			OutReadback->SetStringField(TEXT("font"), Text->Font.FontObject ? Text->Font.FontObject->GetPathName() : FString());
			OutReadback->SetNumberField(TEXT("font_size"), Text->Font.Size);
			OutReadback->SetObjectField(TEXT("color"), FUnrealMCPUtils::ColorToJson(Text->ColorAndOpacity.GetSpecifiedColor()));
			break;
		}
		case ERuntimeStyleKind::Button:
		{
			UButton* Button = Cast<UButton>(Target);
			const FString State = Style->HasField(TEXT("state"))
				? FUnrealMCPUtils::GetStringParam(Style, TEXT("state")).ToLower()
				: TEXT("all");
			if (State != TEXT("all") && State != TEXT("normal") && State != TEXT("hovered")
				&& State != TEXT("pressed") && State != TEXT("disabled"))
			{
				return Fail(TEXT("InvalidRequest"), TEXT("state must be all, normal, hovered, pressed, or disabled"), nullptr, OutCode, OutMessage, OutDetails);
			}
			FButtonStyle StyleValue = Button->WidgetStyle;
			TArray<FSlateBrush*> Brushes;
			if (State == TEXT("all") || State == TEXT("normal")) Brushes.Add(&StyleValue.Normal);
			if (State == TEXT("all") || State == TEXT("hovered")) Brushes.Add(&StyleValue.Hovered);
			if (State == TEXT("all") || State == TEXT("pressed")) Brushes.Add(&StyleValue.Pressed);
			if (State == TEXT("all") || State == TEXT("disabled")) Brushes.Add(&StyleValue.Disabled);
			bool bBrushChanged = false;
			for (FSlateBrush* Brush : Brushes)
			{
				if (ApplyBrushFields(Style, *Brush, OutApplied, OutCode, OutMessage, OutDetails))
				{
					bBrushChanged = true;
				}
			}
			if (bBrushChanged)
			{
				Button->SetStyle(StyleValue);
			}
			if (Style->HasField(TEXT("color_and_opacity")))
			{
				FLinearColor Color;
				if (!ReadColor(Style->TryGetField(TEXT("color_and_opacity")), Color, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Button->SetColorAndOpacity(Color);
				AddApplied(TEXT("color_and_opacity"));
			}
			if (Style->HasField(TEXT("background_color")))
			{
				FLinearColor Color;
				if (!ReadColor(Style->TryGetField(TEXT("background_color")), Color, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Button->SetBackgroundColor(Color);
				AddApplied(TEXT("background_color"));
			}
			OutReadback->SetStringField(TEXT("normal_resource"), ResourcePath(Button->WidgetStyle.Normal));
			break;
		}
		case ERuntimeStyleKind::Progress:
		{
			UProgressBar* Bar = Cast<UProgressBar>(Target);
			if (Style->HasField(TEXT("percent")))
			{
				double Percent = 0.0;
				if (!Style->TryGetNumberField(TEXT("percent"), Percent)
					|| !FMath::IsFinite(Percent) || Percent < 0.0 || Percent > 1.0)
				{
					return Fail(TEXT("InvalidRequest"), TEXT("percent must be from 0 to 1"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Bar->SetPercent(static_cast<float>(Percent));
				AddApplied(TEXT("percent"));
			}
			if (Style->HasField(TEXT("fill_color")))
			{
				FLinearColor Color;
				if (!ReadColor(Style->TryGetField(TEXT("fill_color")), Color, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Bar->SetFillColorAndOpacity(Color);
				AddApplied(TEXT("fill_color"));
			}
			if (Style->HasField(TEXT("is_marquee")))
			{
				bool bMarquee = false;
				if (!Style->TryGetBoolField(TEXT("is_marquee"), bMarquee))
				{
					return Fail(TEXT("InvalidRequest"), TEXT("is_marquee must be a bool"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Bar->SetIsMarquee(bMarquee);
				AddApplied(TEXT("is_marquee"));
			}
			const bool bHasStyleFields = Style->HasField(TEXT("background_texture"))
				|| Style->HasField(TEXT("fill_texture"))
				|| Style->HasField(TEXT("bar_fill_type"))
				|| Style->HasField(TEXT("border_padding"));
			if (bHasStyleFields)
			{
				if (!Bar->GetCachedWidget().IsValid())
				{
					return Fail(TEXT("WidgetNotConstructed"), TEXT("ProgressBar Slate widget is not constructed"), nullptr, OutCode, OutMessage, OutDetails);
				}
				FProgressBarStyle StyleValue = Bar->WidgetStyle;
				auto ApplyTexture = [&Style, &StyleValue, &OutApplied, &OutCode, &OutMessage, &OutDetails](
					const TCHAR* Key, FSlateBrush& Brush)
				{
					const FString Path = FUnrealMCPUtils::GetStringParam(Style, Key);
					FString LoadError;
					UTexture* Texture = Cast<UTexture>(FUnrealMCPUtils::LoadAsset(Path, LoadError));
					if (!Texture)
					{
						return Fail(TEXT("TextureNotFound"), LoadError.IsEmpty() ? TEXT("texture was not found") : LoadError, nullptr, OutCode, OutMessage, OutDetails);
					}
					Brush.SetResourceObject(Texture);
					OutApplied.Add(MakeShared<FJsonValueString>(Key));
					return true;
				};
				if (Style->HasField(TEXT("background_texture"))
					&& !ApplyTexture(TEXT("background_texture"), StyleValue.BackgroundImage))
				{
					return false;
				}
				if (Style->HasField(TEXT("fill_texture"))
					&& !ApplyTexture(TEXT("fill_texture"), StyleValue.FillImage))
				{
					return false;
				}
				if (Style->HasField(TEXT("bar_fill_type")))
				{
					EProgressBarFillType::Type FillType = EProgressBarFillType::LeftToRight;
					if (!ParseProgressFill(FUnrealMCPUtils::GetStringParam(Style, TEXT("bar_fill_type")), FillType))
					{
						return Fail(TEXT("InvalidRequest"), TEXT("bar_fill_type is invalid"), nullptr, OutCode, OutMessage, OutDetails);
					}
					Bar->BarFillType = FillType;
					OutApplied.Add(MakeShared<FJsonValueString>(TEXT("bar_fill_type")));
				}
				if (Style->HasField(TEXT("border_padding")))
				{
					FVector2D Padding;
					if (!ReadVector2(Style->TryGetField(TEXT("border_padding")), Padding, Error))
					{
						return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
					}
					Bar->BorderPadding = Padding;
					OutApplied.Add(MakeShared<FJsonValueString>(TEXT("border_padding")));
				}
				Bar->WidgetStyle = StyleValue;
				Bar->SynchronizeProperties();
			}
			OutReadback->SetNumberField(TEXT("percent"), Bar->Percent);
			OutReadback->SetObjectField(TEXT("fill_color"), FUnrealMCPUtils::ColorToJson(Bar->FillColorAndOpacity));
			break;
		}
		case ERuntimeStyleKind::Border:
		{
			UBorder* Border = Cast<UBorder>(Target);
			FSlateBrush Brush = Border->Background;
			if (ApplyBrushFields(Style, Brush, OutApplied, OutCode, OutMessage, OutDetails))
			{
				Border->SetBrush(Brush);
			}
			if (Style->HasField(TEXT("padding")))
			{
				FMargin Margin;
				if (!ReadMargin(Style->TryGetField(TEXT("padding")), Margin, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Border->SetPadding(Margin);
				AddApplied(TEXT("padding"));
			}
			if (Style->HasField(TEXT("horizontal_alignment")))
			{
				EHorizontalAlignment Alignment = HAlign_Fill;
				if (!ParseHAlign(FUnrealMCPUtils::GetStringParam(Style, TEXT("horizontal_alignment")), Alignment))
				{
					return Fail(TEXT("InvalidRequest"), TEXT("horizontal_alignment must be fill, left, center, or right"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Border->SetHorizontalAlignment(Alignment);
				AddApplied(TEXT("horizontal_alignment"));
			}
			if (Style->HasField(TEXT("vertical_alignment")))
			{
				EVerticalAlignment Alignment = VAlign_Fill;
				if (!ParseVAlign(FUnrealMCPUtils::GetStringParam(Style, TEXT("vertical_alignment")), Alignment))
				{
					return Fail(TEXT("InvalidRequest"), TEXT("vertical_alignment must be fill, top, center, or bottom"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Border->SetVerticalAlignment(Alignment);
				AddApplied(TEXT("vertical_alignment"));
			}
			OutReadback->SetStringField(TEXT("resource"), ResourcePath(Border->Background));
			break;
		}
		case ERuntimeStyleKind::Slider:
		{
			USlider* Slider = Cast<USlider>(Target);
			if (Style->HasField(TEXT("bar_color")))
			{
				FLinearColor Color;
				if (!ReadColor(Style->TryGetField(TEXT("bar_color")), Color, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Slider->SetSliderBarColor(Color);
				AddApplied(TEXT("bar_color"));
			}
			if (Style->HasField(TEXT("handle_color")))
			{
				FLinearColor Color;
				if (!ReadColor(Style->TryGetField(TEXT("handle_color")), Color, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Slider->SetSliderHandleColor(Color);
				AddApplied(TEXT("handle_color"));
			}
			OutReadback->SetObjectField(TEXT("bar_color"), FUnrealMCPUtils::ColorToJson(Slider->SliderBarColor));
			OutReadback->SetObjectField(TEXT("handle_color"), FUnrealMCPUtils::ColorToJson(Slider->SliderHandleColor));
			break;
		}
		case ERuntimeStyleKind::ScrollBox:
		{
			UScrollBox* Scroll = Cast<UScrollBox>(Target);
			if (Style->HasField(TEXT("scroll_bar_visibility")))
			{
				Scroll->SetScrollBarVisibility(VisibilityFromName(
					FUnrealMCPUtils::GetStringParam(Style, TEXT("scroll_bar_visibility"))));
				AddApplied(TEXT("scroll_bar_visibility"));
			}
			if (Style->HasField(TEXT("always_show_scrollbar")))
			{
				bool bAlways = false;
				if (!Style->TryGetBoolField(TEXT("always_show_scrollbar"), bAlways))
				{
					return Fail(TEXT("InvalidRequest"), TEXT("always_show_scrollbar must be a bool"), nullptr, OutCode, OutMessage, OutDetails);
				}
				Scroll->SetAlwaysShowScrollbar(bAlways);
				AddApplied(TEXT("always_show_scrollbar"));
			}
			if (Style->HasField(TEXT("scrollbar_thickness")))
			{
				FVector2D Thickness;
				if (!ReadVector2(Style->TryGetField(TEXT("scrollbar_thickness")), Thickness, Error))
				{
					return Fail(TEXT("InvalidRequest"), Error, nullptr, OutCode, OutMessage, OutDetails);
				}
				Scroll->SetScrollbarThickness(Thickness);
				AddApplied(TEXT("scrollbar_thickness"));
			}
			break;
		}
		default:
			return Fail(TEXT("NotSupportedForWidget"), TEXT("style is not supported for this widget"), nullptr, OutCode, OutMessage, OutDetails);
		}
		return true;
	}
}
