// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Abilities/RecipeTypes.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "WishCraftPlayerController.generated.h"

class UAbilityLoadoutManager;
class UInputMappingContext;
class UUserWidget;
class USoundBase;

/** Fired once a submitted rule has been resolved, successfully or not. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnRuleResolution, bool, bApplied, const FString&, Message);

/**
 *  Basic PlayerController class for a third person game
 *  Manages input mappings and owns the replicated ability loadout
 */
UCLASS(abstract, HideCategories = "Collision Rendering Transformation")
class AWishCraftPlayerController : public APlayerController
{
	GENERATED_BODY()

public:

	AWishCraftPlayerController();

	UPROPERTY(BlueprintAssignable, Category = "Rules")
	FOnRuleResolution OnRuleResolution;

	/** Replicated loadout that owns the token list and the derived ability components. */
	UFUNCTION(BlueprintPure, Category = "Loadout")
	UAbilityLoadoutManager* GetLoadoutManager() const;

	/** Resolves a phrase against the ruleset's phrase book and adds it to the kit. Server only. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Rules")
	bool ApplyPhrase(const FString& Phrase, FString& OutError);

	/** Kept for the rule panel: a phrase is the only thing this accepts now. Server only. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Rules")
	bool ApplyRuleText(const FString& RuleText, FString& OutError);

	/** Starts a model request. Return value means accepted, not yet applied. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Rules")
	bool SubmitRuleText(const FString& RuleText, FString& OutError);

	/** Shows or hides the host rule-entry widget. */
	UFUNCTION(BlueprintCallable, Category = "Rules")
	void ToggleRuleWidget();

	UFUNCTION(BlueprintCallable, Category = "Rules")
	void SetRuleWidgetVisible(bool bVisible);

	/** True while a rule request is in flight, so a second submit cannot race the first. */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Rules")
	bool bRuleRequestPending = false;

	/**
	 * This player's preferred camera. Held on the controller, not the pawn, so a respawn does not reset
	 * it. Deliberately NOT replicated: each player picks their own view, and two players may disagree.
	 * Defaults to the shared framing camera.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "Camera")
	bool bPrefersSharedCamera = true;

	/** Console: Rules "fireballs and invisibility only" */
	UFUNCTION(Exec)
	void Rules(const FString& RuleText);

	/** Console: RulesModel "let me vanish twice as long". Uses the same async path as the panel. */
	UFUNCTION(Exec)
	void RulesModel(const FString& RuleText);

	/** Console: RuleUI - shows or hides the host rule widget. */
	UFUNCTION(Exec)
	void RuleUI();

	/**
	 * Console: TextVFX "hello world" - shows the typed string as a floating billboard sprite ahead of the
	 * pawn. Local only: it is a look, not game state, so nothing is sent to the other machine.
	 */
	UFUNCTION(Exec)
	void TextVFX(const FString& Text);

	/**
	 * Console: RecipeAccept - the last composed answer was right.
	 *
	 * A verdict appends one line to Saved/RecipeFeedback/feedback.jsonl, which is the only way a human label
	 * enters this project. The game records what happened and nothing else: the trainer reads the file, so a
	 * verdict cannot change a cast and a wrong label cannot become a wrong ability.
	 */
	UFUNCTION(Exec)
	void RecipeAccept();

	/** Console: RecipeWrong - the last answer was wrong and there is no better one to name. */
	UFUNCTION(Exec)
	void RecipeWrong();

	/** Console: RecipeMeant 2 - the last answer should have been slot 2 of the kit. */
	UFUNCTION(Exec)
	void RecipeMeant(int32 Slot);

	/**
	 * The rule panel's verdict buttons, so a verdict can be given without the console.
	 *
	 * Each returns true only when a line really reached Saved/RecipeFeedback/feedback.jsonl, so the panel can
	 * tell the player the truth: a verdict pressed before anything has been composed is refused rather than
	 * silently accepted.
	 */
	UFUNCTION(BlueprintCallable, Category = "Rules")
	bool RecordVerdictCorrect();

	UFUNCTION(BlueprintCallable, Category = "Rules")
	bool RecordVerdictWrong();

	/** Slot is 1-based, the way every human-facing surface counts the kit. */
	UFUNCTION(BlueprintCallable, Category = "Rules")
	bool RecordVerdictMeant(int32 Slot);

protected:

	virtual void BeginPlay() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void AcknowledgePossession(APawn* InPawn) override;
	virtual void SetupInputComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	bool ShouldUseTouchControls() const;

	/** Created in the constructor so it exists on the server and on every client. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Loadout")
	TObjectPtr<UAbilityLoadoutManager> AbilityLoadoutManager;

	/** Widget blueprint the host uses to type rules. */
	UPROPERTY(EditDefaultsOnly, Category = "Rules")
	TSubclassOf<UUserWidget> RuleWidgetClass;

	/** Local confirmation tone when a rule is accepted. Empty plays nothing. */
	UPROPERTY(EditDefaultsOnly, Category = "Rules")
	TObjectPtr<USoundBase> ConfirmSound;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> RuleWidget;

	/** Input Mapping Contexts */
	UPROPERTY(EditAnywhere, Category = "Input|Input Mappings")
	TArray<TObjectPtr<UInputMappingContext>> DefaultMappingContexts;

	/** Input Mapping Contexts */
	UPROPERTY(EditAnywhere, Category = "Input|Input Mappings")
	TArray<TObjectPtr<UInputMappingContext>> MobileExcludedMappingContexts;

	/** Mobile controls widget to spawn */
	UPROPERTY(EditAnywhere, Category = "Input|Touch Controls")
	TSubclassOf<UUserWidget> MobileControlsWidgetClass;

	/** Pointer to the mobile controls widget */
	UPROPERTY()
	TObjectPtr<UUserWidget> MobileControlsWidget;

	/** If true, the player will use UMG touch controls even if not playing on mobile platforms */
	UPROPERTY(EditAnywhere, Category = "Input|Touch Controls")
	bool bForceTouchControls = false;

private:

	/** Ends one rule request and reports it on both the delegate and the host's screen. */
	void FinishRuleRequest(bool bApplied, const FString& Message);

	/** Last resort when the model has nothing usable: the phrase book, then a refusal. */
	void ApplyKeywordFallback(const FString& RuleText, const FString& Reason);

	/** Sends RuleText to the composition service and leaves the answer to OnRecipeResponse. */
	void RequestComposedRecipe(const FString& RuleText);

	/** HTTP callback for RequestComposedRecipe. */
	void OnRecipeResponse(FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnectedSuccessfully);

	/**
	 * Appends one line to Saved/RecipeFeedback/feedback.jsonl. Verdict is "accept", "wrong" or "meant";
	 * Intended is the recipe the human said it should have been, or null when they only marked it wrong.
	 * Returns false when nothing was written, either because no answer has been composed yet or because
	 * the file could not be opened for append.
	 */
	bool RecordRecipeFeedback(const TCHAR* Verdict, const FAbilityRecipe* Intended);

	/** The request in flight, so EndPlay can unbind and cancel it. */
	FHttpRequestPtr PendingIntentRequest;

	/** Text of the request in flight. */
	FString PendingComposedText;

	/** What the model last answered, kept so a verdict can name it. */
	FString LastComposedText;
	FAbilityRecipe LastComposedRecipe;
	float LastComposedConfidence = 0.f;
	bool bHasLastComposed = false;

	/**
	 * Where the composition service answers. A loopback URL rather than an asset path, but it is project
	 * data for the same reason the asset paths are: the model runs outside the project.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Rules")
	FString IntentServiceURL = TEXT("http://127.0.0.1:8077/rules");
};
