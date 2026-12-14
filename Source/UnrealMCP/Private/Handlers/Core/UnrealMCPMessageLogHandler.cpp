#include "Handlers/Core/UnrealMCPMessageLogHandler.h"

#include "EdGraphToken.h"
#include "Logging/TokenizedMessage.h"
#include "IMessageLogListing.h"
#include "MessageLogModule.h"
#include "Misc/UObjectToken.h"
#include "Modules/ModuleManager.h"
#include "Utils/UnrealMCPUtils.h"

namespace _MessageLogHandler
{
	const int32 DefaultLimit = 100;
	const int32 MaxLimit = 500;
	const int32 MaxMessageChars = 8192;

	bool ReadOptionalInt(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, bool& bPresent, int32& OutValue, FString& OutError)
	{
		double Number = 0.0;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Params, Key, bPresent, Number, OutError))
		{
			return false;
		}
		if (!bPresent)
		{
			return true;
		}
		if (Number < 0.0 || Number > 2147483647.0)
		{
			OutError = FString::Printf(TEXT("%s must be a non-negative integer"), Key);
			return false;
		}
		const double Rounded = FMath::RoundToDouble(Number);
		if (!FMath::IsNearlyEqual(Number, Rounded))
		{
			OutError = FString::Printf(TEXT("%s must be an integer"), Key);
			return false;
		}
		OutValue = static_cast<int32>(Rounded);
		return true;
	}

	bool ReadOptionalString(const TSharedPtr<FJsonObject>& Params, const TCHAR* Key, FString& OutValue, FString& OutError)
	{
		OutValue.Reset();
		if (!Params.IsValid() || !Params->HasField(Key))
		{
			return true;
		}
		if (!Params->TryGetStringField(Key, OutValue))
		{
			OutError = FString::Printf(TEXT("%s must be a string"), Key);
			return false;
		}
		OutValue.TrimStartAndEndInline();
		return true;
	}

	bool ParseSeverity(const FString& Text, EMessageSeverity::Type& OutSeverity)
	{
		if (Text.Equals(TEXT("critical_error"), ESearchCase::IgnoreCase))
		{
			OutSeverity = EMessageSeverity::CriticalError;
			return true;
		}
		if (Text.Equals(TEXT("error"), ESearchCase::IgnoreCase))
		{
			OutSeverity = EMessageSeverity::Error;
			return true;
		}
		if (Text.Equals(TEXT("performance_warning"), ESearchCase::IgnoreCase))
		{
			OutSeverity = EMessageSeverity::PerformanceWarning;
			return true;
		}
		if (Text.Equals(TEXT("warning"), ESearchCase::IgnoreCase))
		{
			OutSeverity = EMessageSeverity::Warning;
			return true;
		}
		if (Text.Equals(TEXT("info"), ESearchCase::IgnoreCase))
		{
			OutSeverity = EMessageSeverity::Info;
			return true;
		}
		return false;
	}

	const TCHAR* TokenTypeName(EMessageToken::Type Type)
	{
		switch (Type)
		{
		case EMessageToken::Action:
			return TEXT("action");
		case EMessageToken::AssetName:
			return TEXT("asset_name");
		case EMessageToken::Documentation:
			return TEXT("documentation");
		case EMessageToken::Image:
			return TEXT("image");
		case EMessageToken::Object:
			return TEXT("object");
		case EMessageToken::Severity:
			return TEXT("severity");
		case EMessageToken::Text:
			return TEXT("text");
		case EMessageToken::Tutorial:
			return TEXT("tutorial");
		case EMessageToken::URL:
			return TEXT("url");
		case EMessageToken::EdGraph:
			return TEXT("edgraph");
		case EMessageToken::DynamicText:
			return TEXT("dynamic_text");
		default:
			return TEXT("text");
		}
	}

	void AddTokenFields(const TSharedRef<IMessageToken>& Token, const TSharedRef<FJsonObject>& OutToken)
	{
		OutToken->SetStringField(TEXT("type"), TokenTypeName(Token->GetType()));
		OutToken->SetStringField(TEXT("text"), Token->ToText().ToString());

		switch (Token->GetType())
		{
		case EMessageToken::AssetName:
			OutToken->SetStringField(TEXT("asset"), StaticCastSharedRef<FAssetNameToken>(Token)->GetAssetName());
			break;
		case EMessageToken::Object:
			OutToken->SetStringField(TEXT("object"), StaticCastSharedRef<FUObjectToken>(Token)->GetOriginalObjectPathName());
			break;
		case EMessageToken::URL:
			OutToken->SetStringField(TEXT("url"), StaticCastSharedRef<FURLToken>(Token)->GetURL());
			break;
		case EMessageToken::Documentation:
			OutToken->SetStringField(TEXT("documentation"), StaticCastSharedRef<FDocumentationToken>(Token)->GetDocumentationLink());
			break;
		case EMessageToken::EdGraph:
		{
			const TSharedRef<FEdGraphToken> GraphToken = StaticCastSharedRef<FEdGraphToken>(Token);
			if (const UObject* GraphObject = GraphToken->GetGraphObject())
			{
				OutToken->SetStringField(TEXT("graph"), GraphObject->GetPathName());
			}
			if (const UEdGraphPin* Pin = GraphToken->GetPin())
			{
				OutToken->SetStringField(TEXT("pin"), Pin->PinName.ToString());
			}
			break;
		}
		default:
			break;
		}
	}

	TSharedRef<FJsonObject> MessageToJson(
		int32 Index,
		const TSharedRef<FTokenizedMessage>& Message,
		int32 MatchIndex = INDEX_NONE)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("index"), Index);
		if (MatchIndex != INDEX_NONE)
		{
			Object->SetNumberField(TEXT("match_index"), MatchIndex);
		}
		Object->SetStringField(TEXT("severity"), FUnrealMCPUtils::CompileSeverityName(Message->GetSeverity()));

		FString Text = Message->ToText().ToString();
		const int32 TextLength = Text.Len();
		const bool bTextTruncated = TextLength > MaxMessageChars;
		if (bTextTruncated)
		{
			Text.LeftInline(MaxMessageChars);
		}
		Object->SetStringField(TEXT("message"), Text);
		Object->SetBoolField(TEXT("message_truncated"), bTextTruncated);
		Object->SetNumberField(TEXT("message_length"), TextLength);

		const FName Identifier = Message->GetIdentifier();
		if (!Identifier.IsNone())
		{
			Object->SetStringField(TEXT("identifier"), Identifier.ToString());
		}

		TArray<TSharedPtr<FJsonValue>> Tokens;
		const TArray<TSharedRef<IMessageToken>>& MessageTokens = Message->GetMessageTokens();
		Tokens.Reserve(MessageTokens.Num());
		for (const TSharedRef<IMessageToken>& Token : MessageTokens)
		{
			TSharedRef<FJsonObject> TokenObject = MakeShared<FJsonObject>();
			AddTokenFields(Token, TokenObject);
			Tokens.Add(MakeShared<FJsonValueObject>(TokenObject));
		}
		Object->SetArrayField(TEXT("tokens"), Tokens);
		return Object;
	}

	// Stock MessageLogModule has no GetLogListingNames. Probe well-known listings
	// that the editor registers; callers can still pass any registered name to list.
	const TCHAR* GKnownLogNames[] = {
		TEXT("PIE"),
		TEXT("LoadErrors"),
		TEXT("MapCheck"),
		TEXT("AssetCheck"),
		TEXT("BlueprintLog"),
		TEXT("LightingResults"),
		TEXT("PackagingResults"),
		TEXT("SourceControl"),
		TEXT("AnimBlueprintLog"),
		TEXT("UMG"),
		TEXT("MaterialEditor"),
		TEXT("HLODResults"),
		TEXT("TextureStatus"),
		TEXT("AssetTools"),
		TEXT("LocalizationService"),
		TEXT("LogAutomationController"),
		TEXT("CompilerResultsLog"),
		TEXT("UDNParser"),
		TEXT("SlateStyleLog"),
		TEXT("WidgetReflector"),
	};

	void CollectRegisteredLogNames(FMessageLogModule& MessageLogModule, TArray<FName>& OutNames)
	{
		OutNames.Reset();
		for (const TCHAR* Candidate : GKnownLogNames)
		{
			const FName Name(Candidate);
			if (MessageLogModule.IsRegisteredLogListing(Name))
			{
				OutNames.AddUnique(Name);
			}
		}
		OutNames.Sort([](const FName& Left, const FName& Right)
		{
			return Left.LexicalLess(Right);
		});
	}
}

FUnrealMCPResult FUnrealMCPMessageLogHandler::Handle(const FString& Method, const TSharedPtr<FJsonObject>& Params)
{
	if (Method == TEXT("list_logs"))
	{
		return HandleListLogs(Params);
	}
	if (Method == TEXT("list"))
	{
		return HandleList(Params);
	}
	return FUnrealMCPUtils::MethodNotFoundError(GetNamespace(), Method);
}

FUnrealMCPResult FUnrealMCPMessageLogHandler::HandleListLogs(const TSharedPtr<FJsonObject>& Params) const
{
	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>(TEXT("MessageLog"));
	TArray<FName> Names;
	_MessageLogHandler::CollectRegisteredLogNames(MessageLogModule, Names);

	TArray<TSharedPtr<FJsonValue>> Logs;
	Logs.Reserve(Names.Num());
	for (const FName& Name : Names)
	{
		const TSharedRef<IMessageLogListing> Listing = MessageLogModule.GetLogListing(Name);
		const TArray<TSharedRef<FTokenizedMessage>>& Messages = Listing->GetFilteredMessages();

		TSharedRef<FJsonObject> Item = MakeShared<FJsonObject>();
		Item->SetStringField(TEXT("name"), Name.ToString());
		Item->SetStringField(TEXT("label"), Listing->GetLabel().ToString());
		Item->SetBoolField(TEXT("shown"), true);
		Item->SetNumberField(TEXT("page_count"), 1);
		Item->SetNumberField(TEXT("message_count"), Messages.Num());
		Logs.Add(MakeShared<FJsonValueObject>(Item));
	}

	int32 Offset = 0;
	bool bOffsetPresent = false;
	FUnrealMCPResult PageOffsetError;
	if (!FUnrealMCPUtils::ReadOptionalInt(
			Params, TEXT("offset"), 0, MAX_int32, bOffsetPresent, Offset, PageOffsetError))
	{
		return PageOffsetError;
	}
	int32 RequestedLimit = 50;
	FUnrealMCPResult LimitError;
	if (!FUnrealMCPUtils::ReadIntRange(
			Params, TEXT("limit"), 50, 0, 500, RequestedLimit, LimitError))
	{
		return LimitError;
	}
	const int32 Limit = RequestedLimit <= 0 ? Logs.Num() : RequestedLimit;
	const int32 End = FMath::Min(Logs.Num(), Offset + Limit);
	TArray<TSharedPtr<FJsonValue>> Page;
	Page.Reserve(FMath::Max(0, End - Offset));
	for (int32 Index = Offset; Index < End; ++Index)
	{
		Page.Add(Logs[Index]);
	}

	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetArrayField(TEXT("logs"), Page);
	Payload->SetNumberField(TEXT("total"), Logs.Num());
	Payload->SetNumberField(TEXT("offset"), Offset);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), Page.Num());
	Payload->SetBoolField(TEXT("truncated"), End < Logs.Num());
	return FUnrealMCPResult::Ok(Payload);
}

FUnrealMCPResult FUnrealMCPMessageLogHandler::HandleList(const TSharedPtr<FJsonObject>& Params) const
{
	FString LogName;
	FString LogError;
	if (!_MessageLogHandler::ReadOptionalString(Params, TEXT("log"), LogName, LogError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LogError);
	}
	if (LogName.IsEmpty())
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("log is required"));
	}

	FString SeverityText;
	FString SeverityError;
	if (!_MessageLogHandler::ReadOptionalString(Params, TEXT("severity"), SeverityText, SeverityError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), SeverityError);
	}
	bool bHasSeverity = false;
	EMessageSeverity::Type SeverityFilter = EMessageSeverity::Info;
	if (!SeverityText.IsEmpty())
	{
		if (!_MessageLogHandler::ParseSeverity(SeverityText, SeverityFilter))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), FString::Printf(TEXT("Unknown severity '%s'"), *SeverityText));
		}
		bHasSeverity = true;
	}

	FString Text;
	FString TextError;
	if (!_MessageLogHandler::ReadOptionalString(Params, TEXT("text"), Text, TextError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TextError);
	}

	bool bHasPage = false;
	int32 Page = 0;
	FString PageError;
	if (!_MessageLogHandler::ReadOptionalInt(Params, TEXT("page"), bHasPage, Page, PageError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), PageError);
	}

	bool bHasOffset = false;
	int32 Offset = 0;
	FString OffsetError;
	if (!_MessageLogHandler::ReadOptionalInt(Params, TEXT("offset"), bHasOffset, Offset, OffsetError))
	{
		return FUnrealMCPResult::Error(TEXT("InvalidRequest"), OffsetError);
	}

	int32 Limit = _MessageLogHandler::DefaultLimit;
	if (Params.IsValid() && Params->HasField(TEXT("limit")))
	{
		double Number = 0.0;
		bool bPresent = false;
		FString LimitError;
		if (!FUnrealMCPUtils::TryReadPresentNumber(Params, TEXT("limit"), bPresent, Number, LimitError))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), LimitError);
		}
		const double Rounded = FMath::RoundToDouble(Number);
		if (!FMath::IsNearlyEqual(Number, Rounded))
		{
			return FUnrealMCPResult::Error(TEXT("InvalidRequest"), TEXT("limit must be an integer"));
		}
		Limit = FMath::Clamp(static_cast<int32>(Rounded), 1, _MessageLogHandler::MaxLimit);
	}

	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>(TEXT("MessageLog"));
	const FName Name(*LogName);
	if (!MessageLogModule.IsRegisteredLogListing(Name))
	{
		TArray<FName> AllNames;
		_MessageLogHandler::CollectRegisteredLogNames(MessageLogModule, AllNames);
		TArray<FString> Candidates;
		Candidates.Reserve(AllNames.Num());
		for (const FName& Existing : AllNames)
		{
			Candidates.Add(Existing.ToString());
		}
		return FUnrealMCPResult::Error(
			TEXT("LogNotFound"),
			FString::Printf(TEXT("Message log '%s' was not found"), *LogName),
			FUnrealMCPUtils::NotFoundDetails(
				TEXT("log"),
				LogName,
				FUnrealMCPUtils::SuggestNameMatches(Candidates, LogName, 5)));
	}

	// Stock MessageLog has no public page archive API; expose the current filtered page only.
	if (Page != 0)
	{
		return FUnrealMCPResult::Error(
			TEXT("InvalidRequest"),
			TEXT("page must be 0; only the current Message Log page is available"));
	}

	const TSharedRef<IMessageLogListing> Listing = MessageLogModule.GetLogListing(Name);
	const FText Label = Listing->GetLabel();
	const FText PageTitle = FText::GetEmpty();
	const uint32 PageCount = 1;
	const bool bShown = true;
	const TArray<TSharedRef<FTokenizedMessage>> Messages = Listing->GetFilteredMessages();

	TArray<int32> Matched;
	Matched.Reserve(Messages.Num());
	for (int32 Index = 0; Index < Messages.Num(); ++Index)
	{
		const TSharedRef<FTokenizedMessage>& Message = Messages[Index];
		if (bHasSeverity && Message->GetSeverity() > SeverityFilter)
		{
			continue;
		}
		if (!Text.IsEmpty() && !Message->ToText().ToString().Contains(Text, ESearchCase::IgnoreCase))
		{
			continue;
		}
		Matched.Add(Index);
	}

	const int32 MatchedCount = Matched.Num();
	const int32 Start = FMath::Min(Offset, MatchedCount);
	const int32 End = FMath::Min(Start + Limit, MatchedCount);

	TArray<TSharedPtr<FJsonValue>> PageMessages;
	PageMessages.Reserve(End - Start);
	for (int32 MatchIndex = Start; MatchIndex < End; ++MatchIndex)
	{
		const int32 MessageIndex = Matched[MatchIndex];
		PageMessages.Add(MakeShared<FJsonValueObject>(
			_MessageLogHandler::MessageToJson(MessageIndex, Messages[MessageIndex], MatchIndex)));
	}

	TSharedRef<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("log"), Name.ToString());
	Payload->SetStringField(TEXT("label"), Label.ToString());
	Payload->SetBoolField(TEXT("shown"), bShown);
	Payload->SetNumberField(TEXT("page"), Page);
	Payload->SetStringField(TEXT("page_title"), PageTitle.ToString());
	Payload->SetNumberField(TEXT("page_count"), PageCount);
	Payload->SetNumberField(TEXT("total"), Messages.Num());
	Payload->SetNumberField(TEXT("matched"), MatchedCount);
	Payload->SetNumberField(TEXT("offset"), Start);
	Payload->SetNumberField(TEXT("limit"), Limit);
	Payload->SetNumberField(TEXT("count"), PageMessages.Num());
	Payload->SetBoolField(TEXT("truncated"), End < MatchedCount);
	Payload->SetArrayField(TEXT("messages"), PageMessages);
	return FUnrealMCPResult::Ok(Payload);
}
