// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/WishCraftPlayerController.h"

#include "Abilities/AbilityLoadoutManager.h"
#include "Abilities/RecipeTypes.h"
#include "Blueprint/UserWidget.h"
#include "Camera/WishCraftCinematicCameraSubsystem.h"
#include "Combat/SwordCombatComponent.h"
#include "Core/RecipeSettings.h"
#include "Core/WishCraft.h"
#include "Core/WishCraftGameMode.h"
#include "Data/RecipeDefinitions.h"
#include "Data/RulesetDataAsset.h"
#include "Dom/JsonObject.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "HttpModule.h"
#include "InputMappingContext.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Net/UnrealNetwork.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Sound/SoundBase.h"
#include "UI/WorldLabelWidget.h"
#include "Core/RecipeSettings.h"
#include "Widgets/Input/SVirtualJoystick.h"

namespace
{
	/** One statement of one fact, so no entry point words the token-loadout retirement differently. */
	const TCHAR* RetiredRuleMessage = TEXT("Abilities are named by a phrase now: type one such as \"water "
		"shield\" and it takes the next slot of your kit. The ability keys still cast what is in the kit.");

	/**
	 * Wire labels come from RecipeText::BuildWireLabels, so they follow the ruleset's maps and the model can be
	 * retrained without this file moving. Parsing is by label, never index; a value with no label is one the
	 * model cannot ask for, which is how an unimplemented delivery stays unreachable.
	 */
	/** Rebuilt per call because they follow the ruleset: one that loads late must widen them. */
	void BuildLabels(TArray<FString>& OutElements, TArray<FString>& OutDeliveries,
		TArray<FString>& OutShapes, TArray<FString>& OutEffects)
	{
		RecipeText::BuildWireLabels(OutElements, OutDeliveries, OutShapes, OutEffects);
	}

	/** Label for one enum value; empty when the value has no label on the wire. */
	template <typename TEnum>
	FString LabelOf(const TArray<FString>& Labels, TEnum Value)
	{
		const int32 Index = static_cast<int32>(Value);
		return Labels.IsValidIndex(Index) ? Labels[Index] : FString();
	}

	/**
	 * Enum for one wire label; false when this build does not know it. An empty entry is skipped rather than
	 * matched, since matching it would let a blank field name the one value that has to stay out of reach.
	 */
	template <typename TEnum>
	bool ValueOf(const TArray<FString>& Labels, const FString& Label, TEnum& OutValue)
	{
		if (Label.IsEmpty())
		{
			return false;
		}

		for (int32 Index = 0; Index < Labels.Num(); ++Index)
		{
			if (!Labels[Index].IsEmpty() && Label.Equals(Labels[Index], ESearchCase::IgnoreCase))
			{
				OutValue = static_cast<TEnum>(Index);
				return true;
			}
		}
		return false;
	}

	/** Reads a numeric field, leaving OutValue alone when the field is absent. */
	void ReadNumber(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, float& OutValue)
	{
		double Number = 0.0;
		if (Object->TryGetNumberField(Field, Number))
		{
			OutValue = static_cast<float>(Number);
		}
	}

	/**
	 * Reads { "recipe": {...}, "confidence": 0.97 } into OutRecipe.
	 *
	 * An unknown label is a rejection rather than a default: a silently defaulted element is a wrong ability
	 * with no reason shown for it. Effects this build cannot name are dropped instead, because one unknown
	 * child is not worth refusing a readable ability over.
	 */
	bool ParseComposedRecipeJson(const FString& Content, FAbilityRecipe& OutRecipe, float& OutConfidence, FString& OutError)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Content);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = TEXT("The composition service answered with something that is not JSON.");
			return false;
		}

		const TSharedPtr<FJsonObject>* RecipeObject = nullptr;
		if (!Root->TryGetObjectField(TEXT("recipe"), RecipeObject) || !RecipeObject || !RecipeObject->IsValid())
		{
			OutError = TEXT("The composition service answered without a recipe.");
			return false;
		}

		double Confidence = 0.0;
		Root->TryGetNumberField(TEXT("confidence"), Confidence);
		OutConfidence = static_cast<float>(Confidence);

		FAbilityRecipe Recipe;
		FString Label;

		TArray<FString> ElementLabels;
		TArray<FString> DeliveryLabels;
		TArray<FString> ShapeLabels;
		TArray<FString> EffectLabels;
		BuildLabels(ElementLabels, DeliveryLabels, ShapeLabels, EffectLabels);

		if (!(*RecipeObject)->TryGetStringField(TEXT("element"), Label)
			|| !ValueOf(ElementLabels, Label, Recipe.Element))
		{
			OutError = TEXT("The answer named no element this build knows.");
			return false;
		}

		if (!(*RecipeObject)->TryGetStringField(TEXT("delivery"), Label)
			|| !ValueOf(DeliveryLabels, Label, Recipe.Delivery))
		{
			OutError = TEXT("The answer named no delivery this build knows.");
			return false;
		}

		if (!(*RecipeObject)->TryGetStringField(TEXT("shape"), Label)
			|| !ValueOf(ShapeLabels, Label, Recipe.Shape))
		{
			OutError = TEXT("The answer named no shape this build knows.");
			return false;
		}

		FString Form;
		if ((*RecipeObject)->TryGetStringField(TEXT("form"), Form))
		{
			Recipe.Form = FName(*Form);
		}

		ReadNumber(*RecipeObject, TEXT("cooldown"), Recipe.Cooldown);

		const TArray<TSharedPtr<FJsonValue>>* EffectValues = nullptr;
		if ((*RecipeObject)->TryGetArrayField(TEXT("effects"), EffectValues) && EffectValues)
		{
			for (const TSharedPtr<FJsonValue>& Value : *EffectValues)
			{
				const TSharedPtr<FJsonObject>* EffectObject = nullptr;
				if (!Value.IsValid() || !Value->TryGetObject(EffectObject) || !EffectObject || !EffectObject->IsValid())
				{
					continue;
				}

				FEffectSpec Effect;
				FString EffectLabel;
				if (!(*EffectObject)->TryGetStringField(TEXT("type"), EffectLabel)
					|| !ValueOf(EffectLabels, EffectLabel, Effect.EffectType))
				{
					continue;
				}

				// The answer names slots, never numbers, so any argument it omits comes from the effect's own
				// definition. Zero is not neutral here: it sits outside Damage's 1..200 range, so ClampEffectSpec
				// resolves it to the minimum and every composed hit lands as 1 damage, an Absorb as a 1-point
				// shield for 1 second, an Impulse as nothing (Amount <= 0 returns early).
				if (const URulesetDataAsset* Rules = URecipeSettings::GetRuleset())
				{
					if (const UEffectDefinition* Definition = Rules->FindEffect(Effect.EffectType))
					{
						Effect.Amount = Definition->AmountRange.Default;
						Effect.Duration = Definition->DurationRange.Default;
						Effect.Multiplier = Definition->MultiplierRange.Default;
					}
				}

				FString Template;
				if ((*EffectObject)->TryGetStringField(TEXT("template"), Template))
				{
					Effect.Template = FName(*Template);
				}

				ReadNumber(*EffectObject, TEXT("amount"), Effect.Amount);
				ReadNumber(*EffectObject, TEXT("duration"), Effect.Duration);
				ReadNumber(*EffectObject, TEXT("multiplier"), Effect.Multiplier);
				ReadNumber(*EffectObject, TEXT("tick_interval"), Effect.TickInterval);

				Recipe.Effects.Add(Effect);
			}
		}

		if (Recipe.Effects.Num() == 0)
		{
			OutError = TEXT("The answer described an ability that does nothing.");
			return false;
		}

		OutRecipe = Recipe;
		return true;
	}

	/**
	 * Writes one recipe as the object named Identifier, in the label vocabulary the service speaks, so a label
	 * round-trips. The name is a parameter because an unnamed WriteObjectStart() is only legal at the document
	 * root or inside an array; as a keyed value it trips CanWriteObjectWithoutIdentifier() and asserts.
	 */
	void WriteRecipe(const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>>& Writer, const FAbilityRecipe& Recipe, const TCHAR* Identifier)
	{
		TArray<FString> ElementLabels;
		TArray<FString> DeliveryLabels;
		TArray<FString> ShapeLabels;
		TArray<FString> EffectLabels;
		BuildLabels(ElementLabels, DeliveryLabels, ShapeLabels, EffectLabels);

		Writer->WriteObjectStart(Identifier);
		Writer->WriteValue(TEXT("element"), LabelOf(ElementLabels, Recipe.Element));
		Writer->WriteValue(TEXT("delivery"), LabelOf(DeliveryLabels, Recipe.Delivery));
		Writer->WriteValue(TEXT("shape"), LabelOf(ShapeLabels, Recipe.Shape));
		Writer->WriteValue(TEXT("form"), Recipe.Form.ToString());
		Writer->WriteValue(TEXT("cooldown"), Recipe.Cooldown);

		Writer->WriteArrayStart(TEXT("effects"));
		for (const FEffectSpec& Effect : Recipe.Effects)
		{
			Writer->WriteObjectStart();
			Writer->WriteValue(TEXT("type"), LabelOf(EffectLabels, Effect.EffectType));
			Writer->WriteValue(TEXT("template"), Effect.Template.ToString());
			Writer->WriteValue(TEXT("amount"), Effect.Amount);
			Writer->WriteValue(TEXT("duration"), Effect.Duration);
			Writer->WriteValue(TEXT("multiplier"), Effect.Multiplier);
			Writer->WriteValue(TEXT("tick_interval"), Effect.TickInterval);
			Writer->WriteObjectEnd();
		}
		Writer->WriteArrayEnd();

		Writer->WriteObjectEnd();
	}

	/** How far ahead of the pawn a typed string is shown, in centimetres. */
	constexpr float TextVfxForwardOffset = 220.f;

	/** How far above the pawn's origin a typed string is shown, in centimetres. */
	constexpr float TextVfxHeightOffset = 110.f;

	/** How long a typed string stays on screen, in seconds. A label has no motion of its own to retire it. */
	constexpr float TextVfxSeconds = 2.f;

	/** How much of that tail is spent dimming, so the string goes out instead of blinking off. */
	constexpr float TextVfxFadeSeconds = 0.2f;
}

AWishCraftPlayerController::AWishCraftPlayerController()
{
	// A default subobject so the manager exists on the server AND on every client.
	AbilityLoadoutManager = CreateDefaultSubobject<UAbilityLoadoutManager>(TEXT("AbilityLoadoutManager"));
}

UAbilityLoadoutManager* AWishCraftPlayerController::GetLoadoutManager() const
{
	return AbilityLoadoutManager;
}

void AWishCraftPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AWishCraftPlayerController, bPrefersSharedCamera);
}

void AWishCraftPlayerController::ServerSetPrefersSharedCamera_Implementation(bool bPrefersShared)
{
	bPrefersSharedCamera = bPrefersShared;
}

void AWishCraftPlayerController::ServerRestartMatch_Implementation()
{
	if (AWishCraftGameMode* WishGameMode = GetWorld() ? GetWorld()->GetAuthGameMode<AWishCraftGameMode>() : nullptr)
	{
		WishGameMode->RestartMatch();
	}
}

void AWishCraftPlayerController::BeginPlay()
{
	Super::BeginPlay();

	// The ability HUD sits under the score and the end screen. Created for every local player and left up for
	// the whole match: it is the only place a cooldown or a running status is visible.
	if (IsLocalPlayerController() && HUDWidgetClass && !HUDWidget)
	{
		HUDWidget = CreateWidget<UUserWidget>(this, HUDWidgetClass);

		if (HUDWidget)
		{
			HUDWidget->AddToPlayerScreen(0);
		}
	}

	// Every local player shows the score, host and client alike; the widget reads the GameState itself.
	if (IsLocalPlayerController() && ScoreWidgetClass && !ScoreWidget)
	{
		ScoreWidget = CreateWidget<UUserWidget>(this, ScoreWidgetClass);

		if (ScoreWidget)
		{
			ScoreWidget->AddToPlayerScreen(1);
		}
	}

	// Built up front and collapsed, so the match ending does not pay for widget construction on that frame
	if (IsLocalPlayerController() && MatchEndWidgetClass && !MatchEndWidget)
	{
		MatchEndWidget = CreateWidget<UUserWidget>(this, MatchEndWidgetClass);

		if (MatchEndWidget)
		{
			MatchEndWidget->AddToPlayerScreen(2);
		}
	}

	if (IsLocalPlayerController() && ShouldUseTouchControls())
	{
		MobileControlsWidget = CreateWidget<UUserWidget>(this, MobileControlsWidgetClass);

		if (MobileControlsWidget)
		{
			MobileControlsWidget->AddToPlayerScreen(0);

		} else {

			UE_LOG(LogWishCraft, Error, TEXT("Could not spawn mobile controls widget."));

		}

	}

	// The host gets the rule panel up front so it can type the rules before playing.
	if (HasAuthority() && IsLocalPlayerController())
	{
		UE_LOG(LogSandbox, Log, TEXT("Host controller ready - opening the rule panel"));
		SetRuleWidgetVisible(true);
	}
}

void AWishCraftPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);

	if (!AbilityLoadoutManager)
	{
		return;
	}

	// The rules live on the GameState, so even a controller that joined after the host typed them pulls
	// them from that one replicated source. A fresh pawn starts with empty States, so cooldowns are expired.
	AbilityLoadoutManager->PullRulesetFromGameState();
	AbilityLoadoutManager->PushLoadoutToPawn();
}

void AWishCraftPlayerController::AcknowledgePossession(APawn* InPawn)
{
	Super::AcknowledgePossession(InPawn);

	if (AbilityLoadoutManager)
	{
		AbilityLoadoutManager->PushLoadoutToPawn();
	}
}

void AWishCraftPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();

	if (IsLocalPlayerController())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			for (UInputMappingContext* CurrentContext : DefaultMappingContexts)
			{
				Subsystem->AddMappingContext(CurrentContext, 0);
			}

			if (!ShouldUseTouchControls())
			{
				for (UInputMappingContext* CurrentContext : MobileExcludedMappingContexts)
				{
					Subsystem->AddMappingContext(CurrentContext, 0);
				}
			}
		}
	}
}

void AWishCraftPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (PendingIntentRequest.IsValid())
	{
		PendingIntentRequest->OnProcessRequestComplete().Unbind();
		PendingIntentRequest->CancelRequest();
		PendingIntentRequest.Reset();
	}
	bRuleRequestPending = false;
	Super::EndPlay(EndPlayReason);
}

bool AWishCraftPlayerController::SubmitRuleText(const FString& RuleText, FString& OutError)
{
	OutError.Empty();
	if (!HasAuthority() || !IsLocalPlayerController())
	{
		OutError = TEXT("Only the host can edit rules.");
		return false;
	}
	if (bRuleRequestPending)
	{
		OutError = TEXT("A rule request is already being checked. Please wait.");
		return false;
	}
	if (RuleText.TrimStartAndEnd().IsEmpty() || RuleText.Len() > 2048)
	{
		OutError = TEXT("Type a rule of 1 to 2048 characters.");
		return false;
	}

	// Accepted, not yet applied: the answer arrives on the HTTP callback, so the flag is set here.
	bRuleRequestPending = true;
	RequestComposedRecipe(RuleText.TrimStartAndEnd());
	return true;
}

void AWishCraftPlayerController::RequestComposedRecipe(const FString& RuleText)
{
	const FString URL = URecipeSettings::Get().RecipeServiceURL;
	if (URL.IsEmpty())
	{
		ApplyKeywordFallback(RuleText, TEXT("No composition service is configured "
			"(Project Settings > Game > WishCraft Recipes > Recipe Service URL)."));
		return;
	}

	// Body shape is load-bearing: the service reads "text" and nothing else, and keeps its answer to
	// {recipe, confidence}. Logging must never add a key here.
	FString Body;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Body);
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("text"), RuleText);
	Writer->WriteObjectEnd();
	Writer->Close();

	PendingComposedText = RuleText;

	PendingIntentRequest = FHttpModule::Get().CreateRequest();
	PendingIntentRequest->SetURL(URL);
	PendingIntentRequest->SetVerb(TEXT("POST"));
	PendingIntentRequest->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	PendingIntentRequest->SetContentAsString(Body);
	PendingIntentRequest->SetTimeout(10.f);
	PendingIntentRequest->OnProcessRequestComplete().BindUObject(this, &AWishCraftPlayerController::OnRecipeResponse);

	if (!PendingIntentRequest->ProcessRequest())
	{
		PendingIntentRequest.Reset();
		ApplyKeywordFallback(RuleText, TEXT("The composition service could not be reached."));
	}
}

void AWishCraftPlayerController::OnRecipeResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnectedSuccessfully)
{
	const FString RuleText = PendingComposedText;
	PendingComposedText.Reset();
	PendingIntentRequest.Reset();

	if (!bConnectedSuccessfully || !Response.IsValid())
	{
		ApplyKeywordFallback(RuleText, TEXT("The composition service did not answer. Is it running?"));
		return;
	}

	if (Response->GetResponseCode() != 200)
	{
		ApplyKeywordFallback(RuleText, FString::Printf(TEXT("The composition service returned HTTP %d."),
			Response->GetResponseCode()));
		return;
	}

	FAbilityRecipe Recipe;
	float Confidence = 0.f;
	FString Error;
	if (!ParseComposedRecipeJson(Response->GetContentAsString(), Recipe, Confidence, Error))
	{
		ApplyKeywordFallback(RuleText, Error);
		return;
	}

	// Remembered before it is applied: a verdict names the answer, whether or not the ruleset takes it.
	LastComposedText = RuleText;
	LastComposedRecipe = Recipe;
	LastComposedConfidence = Confidence;
	bHasLastComposed = true;

	// The ability wears the name the player specified. The service answers with a recipe and a confidence and
	// never a name of its own, so the sentence it accepted is the only name there is to show - and it is the one
	// the player will recognise on the pip and over the cast.
	Recipe.DisplayName = RuleText.TrimStartAndEnd();

	// Set here rather than at the verdict broadcast, because this is the only place that knows a model answer
	// exists: the refusal paths below still answered from the model and are worth correcting.
	bLastResolutionFromModel = true;

	UE_LOG(LogSandbox, Log, TEXT("Composed \"%s\" => %s (%.4f)"), *RuleText, *Recipe.ToString(), Confidence);

	UAbilityLoadoutManager* Manager = GetLoadoutManager();
	if (!Manager)
	{
		FinishRuleRequest(false, TEXT("The loadout is not ready yet. Try again in a moment."));
		return;
	}

	FString Rejection;
	if (!Manager->ServerAddComposedRecipe(Recipe, Rejection))
	{
		FinishRuleRequest(false, Rejection);
		return;
	}

	// Name the slot rather than the count: the slot is what a correction later has to point at.
	FinishRuleRequest(true, FString::Printf(TEXT("%s for slot %d."), *Recipe.ToString(), Manager->GetSlotCount()));
}

void AWishCraftPlayerController::ApplyKeywordFallback(const FString& RuleText, const FString& Reason)
{
	// Answered from the phrase book, not the model, so there is nothing here for a verdict to be about.
	bLastResolutionFromModel = false;

	UE_LOG(LogSandbox, Warning, TEXT("Composition fallback: %s"), *Reason);

	// The phrase book is the layer under the model: a sentence a row already names needs no composition, and
	// it is the only path that answers with the service down. Called directly rather than through ApplyPhrase
	// so this reports exactly once.
	UAbilityLoadoutManager* Manager = GetLoadoutManager();
	FString PhraseError;
	if (Manager && Manager->ServerAddPhrase(RuleText, PhraseError))
	{
		FinishRuleRequest(true, FString::Printf(TEXT("%s is now slot %d."),
			*RuleText.TrimStartAndEnd(), Manager->GetSlotCount()));
		return;
	}

	FinishRuleRequest(false, FString::Printf(TEXT("Rules rejected: %s"), *Reason));
}

void AWishCraftPlayerController::FinishRuleRequest(bool bApplied, const FString& Message)
{
	bRuleRequestPending = false;
	PendingIntentRequest.Reset();

	// Local confirmation tone: SubmitRuleText is authority-only, so the machine here is the host's own and a
	// rule panel is that host's screen rather than a world event - hence 2D. The tone is set on the Blueprint.
	if (bApplied && ConfirmSound)
	{
		UGameplayStatics::PlaySound2D(this, ConfirmSound);
	}
	UE_LOG(LogSandbox, Log, TEXT("Intent request finished (%s): %s"), bApplied ? TEXT("applied") : TEXT("unchanged"), *Message);
	OnRuleResolution.Broadcast(bApplied, Message);
	ClientMessage(Message, NAME_None, 6.f);
}

void AWishCraftPlayerController::RulesModel(const FString& RuleText)
{
	FString Error;
	if (!SubmitRuleText(RuleText, Error))
	{
		// No ClientMessage here: the phrase path reports through FinishRuleRequest, which already
		// prints the message. Saying it twice put two identical lines on screen.
		UE_LOG(LogSandbox, Warning, TEXT("Phrase request rejected: %s"), *Error);
	}
}

bool AWishCraftPlayerController::ApplyPhrase(const FString& Phrase, FString& OutError)
{
	if (!HasAuthority() || !IsLocalPlayerController())
	{
		OutError = TEXT("Only the host can edit rules.");
		return false;
	}
	if (Phrase.TrimStartAndEnd().IsEmpty() || Phrase.Len() > 256)
	{
		OutError = TEXT("Type a phrase of 1 to 256 characters, such as \"water shield\".");
		return false;
	}

	UAbilityLoadoutManager* Manager = GetLoadoutManager();
	if (!Manager)
	{
		OutError = TEXT("The loadout is not ready yet. Try again in a moment.");
		FinishRuleRequest(false, OutError);
		return false;
	}

	const bool bAdded = Manager->ServerAddPhrase(Phrase, OutError);
	if (bAdded)
	{
		FinishRuleRequest(true, FString::Printf(TEXT("%s is now slot %d."),
			*Phrase.TrimStartAndEnd(), Manager->GetSlotCount()));
	}
	else
	{
		FinishRuleRequest(false, OutError);
	}
	return bAdded;
}

bool AWishCraftPlayerController::ApplyRuleText(const FString& RuleText, FString& OutError)
{
	// The typed sentence path is retired; the panel's text box now feeds the phrase book.
	return ApplyPhrase(RuleText, OutError);
}

void AWishCraftPlayerController::Rules(const FString& RuleText)
{
	FString Error;
	const bool bApplied = ApplyRuleText(RuleText, Error);

	UE_LOG(LogSandbox, Log, TEXT("Rules \"%s\" => %s"), *RuleText, bApplied ? TEXT("applied") : *Error);

	ClientMessage(bApplied ? FString(TEXT("Rules applied.")) : FString::Printf(TEXT("Rules rejected: %s"), *Error), NAME_None, 6.f);
}

void AWishCraftPlayerController::RuleUI()
{
	ToggleRuleWidget();
}

void AWishCraftPlayerController::ToggleRuleWidget()
{
	const bool bCurrentlyVisible = RuleWidget && RuleWidget->IsInViewport();
	SetRuleWidgetVisible(!bCurrentlyVisible);
}

void AWishCraftPlayerController::SetRuleWidgetVisible(bool bVisible)
{
	if (!IsLocalPlayerController())
	{
		return;
	}

	if (bVisible)
	{
		if (!RuleWidget)
		{
			UClass* WidgetClass = RuleWidgetClass ? RuleWidgetClass.Get() : nullptr;
			if (!WidgetClass)
			{
				// Authored on the controller Blueprint: a path here would be a second source of truth for a
				// class the CDO already carries.
				UE_LOG(LogSandbox, Warning, TEXT("No rule widget class is set on %s (Rules > Rule Widget Class)."),
					*GetClass()->GetName());
				return;
			}

			RuleWidget = CreateWidget<UUserWidget>(this, WidgetClass);
		}

		if (!RuleWidget)
		{
			return;
		}

		if (!RuleWidget->IsInViewport())
		{
			RuleWidget->AddToPlayerScreen(10);
		}

		FInputModeGameAndUI InputMode;
		InputMode.SetHideCursorDuringCapture(false);
		SetInputMode(InputMode);
		bShowMouseCursor = true;

		UE_LOG(LogSandbox, Log, TEXT("Rule panel shown"));
	}
	else
	{
		if (RuleWidget && RuleWidget->IsInViewport())
		{
			RuleWidget->RemoveFromParent();
		}

		SetInputMode(FInputModeGameOnly());
		bShowMouseCursor = false;

		UE_LOG(LogSandbox, Log, TEXT("Rule panel hidden - gameplay input restored"));
	}
}

void AWishCraftPlayerController::TextVFX(const FString& Text)
{
	if (Text.TrimStartAndEnd().IsEmpty() || !IsLocalController())
	{
		return;
	}

	APawn* MyPawn = GetPawn();
	UWorld* World = GetWorld();
	if (!MyPawn || !World)
	{
		return;
	}

	// Ahead of the pawn and above its origin, so the label reads as belonging to whoever cast it.
	const FVector Origin = MyPawn->GetActorLocation()
		+ MyPawn->GetActorForwardVector() * TextVfxForwardOffset
		+ FVector(0.f, 0.f, TextVfxHeightOffset);

	if (!UWorldLabelWidget::Spawn(World, URecipeSettings::GetWorldLabelClass(), Origin, FText::FromString(Text),
		FLinearColor::White, TextVfxSeconds, TextVfxFadeSeconds))
	{
		UE_LOG(LogSandbox, Warning, TEXT("TextVFX could not spawn: no world label class "
			"(Project Settings > Game > WishCraft Recipes > World Label Class)."));
	}
}

void AWishCraftPlayerController::CinematicShot(const FString& ShotName)
{
	if (ShotName.TrimStartAndEnd().IsEmpty() || !IsLocalController())
	{
		return;
	}

	UWorld* World = GetWorld();
	UWishCraftCinematicCameraSubsystem* Cinematics = World ? World->GetSubsystem<UWishCraftCinematicCameraSubsystem>() : nullptr;
	if (!Cinematics)
	{
		return;
	}

	if (!Cinematics->PreviewShot(FName(*ShotName.TrimStartAndEnd()), this))
	{
		UE_LOG(LogWishCraft, Warning, TEXT("CinematicShot: no shot named '%s' in the shared camera's CinematicShots data asset."), *ShotName);
	}
}

void AWishCraftPlayerController::CinematicShotStop()
{
	UWorld* World = GetWorld();
	if (UWishCraftCinematicCameraSubsystem* Cinematics = World ? World->GetSubsystem<UWishCraftCinematicCameraSubsystem>() : nullptr)
	{
		Cinematics->StopAllShots();
	}
}

void AWishCraftPlayerController::SwordCombo(const FString& ComboName)
{
	APawn* MyPawn = GetPawn();
	USwordCombatComponent* Combat = MyPawn ? MyPawn->FindComponentByClass<USwordCombatComponent>() : nullptr;
	if (!Combat)
	{
		return;
	}

	const FString Name = ComboName.TrimStartAndEnd();
	FName FirstAction;
	if (Name.Equals(TEXT("Backup"), ESearchCase::IgnoreCase) || Name.Equals(TEXT("Current"), ESearchCase::IgnoreCase))
	{
		FirstAction = FName(TEXT("LightSlash"));
	}
	else if (Name.Equals(TEXT("Mega"), ESearchCase::IgnoreCase) || Name.Equals(TEXT("Default"), ESearchCase::IgnoreCase))
	{
		FirstAction = FName(TEXT("MegaCombo1"));
	}
	else
	{
		FirstAction = FName(*Name);
	}

	if (!Combat->SetActiveCombo(FirstAction))
	{
		UE_LOG(LogWishCraft, Warning, TEXT("SwordCombo: '%s' is not an attack action in the combat data."), *Name);
	}
}

void AWishCraftPlayerController::RecipeAccept()
{
	RecordVerdictCorrect();
}

void AWishCraftPlayerController::RecipeWrong()
{
	RecordVerdictWrong();
}

void AWishCraftPlayerController::RecipeMeant(int32 Slot)
{
	RecordVerdictMeant(Slot);
}

bool AWishCraftPlayerController::RecordVerdictCorrect()
{
	return RecordRecipeFeedback(TEXT("accept"), &LastComposedRecipe);
}

bool AWishCraftPlayerController::RecordVerdictWrong()
{
	return RecordRecipeFeedback(TEXT("wrong"), nullptr);
}

bool AWishCraftPlayerController::RecordVerdictMeant(int32 Slot)
{
	// Slots are 1-based everywhere a human sees them, including the HUD line the verdict is answering.
	UAbilityLoadoutManager* Manager = GetLoadoutManager();
	const int32 Index = Slot - 1;

	if (!Manager || !Manager->Loadout.IsValidIndex(Index))
	{
		UE_LOG(LogSandbox, Warning, TEXT("RecipeMeant %d: the kit has no slot %d"), Slot, Slot);
		return false;
	}

	LastComposedRecipe = Manager->Loadout[Index];
	return RecordRecipeFeedback(TEXT("meant"), &LastComposedRecipe);
}

bool AWishCraftPlayerController::RecordRecipeFeedback(const TCHAR* Verdict, const FAbilityRecipe* Intended)
{
	if (!bHasLastComposed)
	{
		UE_LOG(LogSandbox, Warning, TEXT("No composed answer to judge yet - ask for a composition first."));
		return false;
	}

	const FString Path = FPaths::ProjectSavedDir() / TEXT("RecipeFeedback/feedback.jsonl");

	FString Line;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);

	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("text"), LastComposedText);
	Writer->WriteValue(TEXT("verdict"), FString(Verdict));
	Writer->WriteValue(TEXT("confidence"), LastComposedConfidence);

	// The answer as it arrived, so a retrain can tell "wrong" from "right but not what I wanted".
	WriteRecipe(Writer, LastComposedRecipe, TEXT("answer"));

	if (Intended)
	{
		WriteRecipe(Writer, *Intended, TEXT("intended"));
	}

	Writer->WriteObjectEnd();
	Writer->Close();

	Line += LINE_TERMINATOR;

	if (FFileHelper::SaveStringToFile(Line, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
		&IFileManager::Get(), EFileWrite::FILEWRITE_Append))
	{
		UE_LOG(LogSandbox, Log, TEXT("Recorded %s for \"%s\" in %s"), Verdict, *LastComposedText, *Path);
		return true;
	}

	UE_LOG(LogSandbox, Warning, TEXT("Could not append to %s"), *Path);
	return false;
}

bool AWishCraftPlayerController::ShouldUseTouchControls() const
{
	return SVirtualJoystick::ShouldDisplayTouchInterface() || bForceTouchControls;
}
