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

/** Manages input mappings and owns the replicated ability loadout. */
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
	 * True when the last finished rule request was answered by the composition model, false when it came from the
	 * phrase book or never reached the model at all. The rule panel shows its verdict buttons only while there is an
	 * answer worth judging; a phrase-book answer is not one, and judging it would record a verdict against whatever
	 * the model said last time.
	 */
	UPROPERTY(BlueprintReadOnly, Transient, Category = "Rules")
	bool bLastResolutionFromModel = false;

	/**
	 * This player's preferred camera. Held on the controller so a respawn does not reset it, and deliberately
	 * not applied to anyone else's screen: each player picks their own view. Defaults to the shared framing camera.
	 * Replicated only so the server knows which camera that player is looking through when it resolves aim.
	 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "Camera")
	bool bPrefersSharedCamera = true;

	/** Server only: records the choice a client made locally, which never arrives on its own. */
	UFUNCTION(Server, Reliable)
	void ServerSetPrefersSharedCamera(bool bPrefersShared);

	/** Ends the current match from any screen: the server clears the tally and respawns everyone. */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "Match")
	void ServerRestartMatch();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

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
	 * Console: TextVFX "hello world" - the typed string as a billboard ahead of the pawn. Local only: a look,
	 * not game state, so nothing is sent to the other machine.
	 */
	UFUNCTION(Exec)
	void TextVFX(const FString& Text);

	/**
	 * Console: CinematicShot ComboEnd - plays a cinematic shot authored in the shared camera's CinematicShots data
	 * asset on this screen only. Local preview: a look, never sent to the other machine.
	 */
	UFUNCTION(Exec)
	void CinematicShot(const FString& ShotName);

	/** Console: CinematicShotStop - ends any cinematic shot running on this screen. */
	UFUNCTION(Exec)
	void CinematicShotStop();

	/**
	 * Console: SwordCombo Backup - switches the attack chain your fighter starts from neutral.
	 * "Mega" (default) runs the mega combo (MegaCombo1 -> MegaCombo2); "Backup" runs the original
	 * Light Slash -> Light Slash II -> Rising Slash -> Heavy Cleave chain. Any other text is taken as an
	 * attack ActionId in DA_SwordCombat.
	 */
	UFUNCTION(Exec)
	void SwordCombo(const FString& ComboName);

	/**
	 * Console: RecipeAccept - the last composed answer was right.
	 *
	 * A verdict appends one line to Saved/RecipeFeedback/feedback.jsonl, the only way a human label enters
	 * this project. The game records and nothing else, so a verdict cannot change a cast.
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
	 * Each returns true only when a line really reached feedback.jsonl, so a verdict pressed before anything
	 * was composed is refused rather than silently accepted.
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

	/** Match score widget, created once for every local player. */
	UPROPERTY(EditDefaultsOnly, Category = "Match")
	TSubclassOf<UUserWidget> ScoreWidgetClass;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> ScoreWidget;

	/** End-of-match screen, created once for every local player and collapsed until someone wins. */
	UPROPERTY(EditDefaultsOnly, Category = "Match")
	TSubclassOf<UUserWidget> MatchEndWidgetClass;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> MatchEndWidget;

	/**
	 * This player's ability HUD: one pip per slot with its cooldown, and the statuses running on their pawn.
	 * A class rather than a hard reference, because the look is a widget blueprint and this is code.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "HUD")
	TSubclassOf<UUserWidget> HUDWidgetClass;

	UPROPERTY(Transient)
	TObjectPtr<UUserWidget> HUDWidget;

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

	UPROPERTY(EditAnywhere, Category = "Input|Touch Controls")
	TSubclassOf<UUserWidget> MobileControlsWidgetClass;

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
	 * Appends one line to Saved/RecipeFeedback/feedback.jsonl. Verdict is "accept", "wrong" or "meant", and
	 * Intended is the recipe the human said it should have been, or null when they only marked it wrong.
	 * Returns false when nothing was written: no answer composed yet, or the file could not be opened.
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
	 * Where the composition service answers. A URL rather than an asset path, but project data all the same:
	 * the model runs outside the project.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "Rules")
	FString IntentServiceURL = TEXT("http://127.0.0.1:8077/rules");
};
