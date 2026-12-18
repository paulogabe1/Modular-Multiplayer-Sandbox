// Copyright Epic Games, Inc. All Rights Reserved.

#include "Core/WishCraftGameMode.h"

// LogSandbox is declared in RecipeTypes.h, not in Core/WishCraft.h.
#include "Abilities/RecipeTypes.h"
#include "Core/WishCraft.h"
#include "Core/WishCraftGameState.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Match/HealthComponent.h"
#include "TimerManager.h"

AWishCraftGameMode::AWishCraftGameMode()
{
	// Pawn and controller classes are set on the derived Blueprint (BP_ThirdPersonGameMode).
	// GameStateClass is deliberately NOT set here: that Blueprint overrides the property, and a
	// Blueprint value beats a constructor default. It is pinned in PreInitializeComponents instead.
}

void AWishCraftGameMode::PreInitializeComponents()
{
	// Set before Super. AGameModeBase::PreInitializeComponents is what reads GameStateClass to spawn
	// the GameState, and BP_ThirdPersonGameMode overrides the property to plain GameStateBase. This
	// assignment runs after the Blueprint has applied its values but before the spawn, so it is the
	// one place a Blueprint cannot override.
	GameStateClass = AWishCraftGameState::StaticClass();

	Super::PreInitializeComponents();
}

void AWishCraftGameMode::BeginPlay()
{
	Super::BeginPlay();

	// The tally lives on the GameState because clients have to read it; hand it the authored match length.
	if (AWishCraftGameState* WishGameState = GetGameState<AWishCraftGameState>())
	{
		WishGameState->ServerResetScores(MaxRounds);
	}
}

AActor* AWishCraftGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	TArray<AActor*> PlayerStarts;
	UGameplayStatics::GetAllActorsOfClass(GetWorld(), APlayerStart::StaticClass(), PlayerStarts);
	if (PlayerStarts.IsEmpty())
	{
		return Super::ChoosePlayerStart_Implementation(Player);
	}

	PlayerStarts.Sort([](const AActor& A, const AActor& B)
	{
		const FVector LA = A.GetActorLocation();
		const FVector LB = B.GetActorLocation();
		return LA.X != LB.X ? LA.X < LB.X : LA.Y < LB.Y;
	});

	AActor* BestStart = PlayerStarts[0];
	float BestScore = -TNumericLimits<float>::Max();
	bool bHasOtherPawn = false;
	for (AActor* Start : PlayerStarts)
	{
		float NearestOther = TNumericLimits<float>::Max();
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			APlayerController* OtherController = It->Get();
			if (!OtherController || OtherController == Player)
			{
				continue;
			}
			if (APawn* OtherPawn = OtherController->GetPawn())
			{
				NearestOther = FMath::Min(NearestOther, FVector::Dist2D(OtherPawn->GetActorLocation(), Start->GetActorLocation()));
				bHasOtherPawn = true;
			}
		}
		const float Score = bHasOtherPawn ? NearestOther : -Start->GetActorLocation().X;
		if (Score > BestScore)
		{
			BestScore = Score;
			BestStart = Start;
		}
	}
	return BestStart;
}

void AWishCraftGameMode::HandlePlayerDeath(APawn* DeadPawn, AActor* Killer)
{
	if (!HasAuthority() || !DeadPawn)
	{
		return;
	}

	APlayerController* VictimController = Cast<APlayerController>(DeadPawn->GetController());

	// The projectile passes its instigator, so the killer arrives as a pawn
	APawn* KillerPawn = Cast<APawn>(Killer);
	APlayerController* KillerController = KillerPawn ? Cast<APlayerController>(KillerPawn->GetController()) : nullptr;

	if (KillerController && KillerController != VictimController)
	{
		AWishCraftGameState* WishGameState = GetGameState<AWishCraftGameState>();
		const bool bWon = WishGameState && WishGameState->ServerRecordKill(KillerController->PlayerState);

		UE_LOG(LogSandbox, Log, TEXT("%s killed %s (score %d/%d)"),
			*GetNameSafe(KillerController), *GetNameSafe(DeadPawn),
			WishGameState ? WishGameState->GetKills(KillerController->PlayerState) : 0,
			WishGameState ? WishGameState->GetRoundsToWin() : MaxRounds);

		if (bWon)
		{
			bMatchOver = true;
			UE_LOG(LogSandbox, Log, TEXT("Match over - %s took the majority of %d rounds"),
				*GetNameSafe(KillerController), MaxRounds);
		}
	}
	else
	{
		UE_LOG(LogSandbox, Log, TEXT("%s died with no credited killer"), *GetNameSafe(DeadPawn));
	}

	if (bMatchOver || !VictimController)
	{
		return;
	}

	// One timer per controller: the handle is local because the timer manager keeps the registration
	FTimerHandle RespawnHandle;
	GetWorldTimerManager().SetTimer(RespawnHandle,
		FTimerDelegate::CreateUObject(this, &AWishCraftGameMode::HandleRespawn, VictimController),
		FMath::Max(0.1f, RespawnDelay), false);
}

void AWishCraftGameMode::HandleRespawn(APlayerController* PlayerController)
{
	RespawnPlayer(PlayerController);
}

void AWishCraftGameMode::RespawnPlayer(APlayerController* PlayerController)
{
	if (!PlayerController || bMatchOver)
	{
		return;
	}

	// Replace the pawn outright so health, ability components and timers all start clean
	if (APawn* DeadPawn = PlayerController->GetPawn())
	{
		PlayerController->UnPossess();
		DeadPawn->Destroy();
	}

	RestartPlayer(PlayerController);

	APawn* NewPawn = PlayerController->GetPawn();
	if (!NewPawn)
	{
		UE_LOG(LogSandbox, Warning, TEXT("Respawn failed for %s - no PlayerStart found in the level"), *GetNameSafe(PlayerController));
		return;
	}

	if (UHealthComponent* NewHealth = NewPawn->FindComponentByClass<UHealthComponent>())
	{
		NewHealth->ResetHealth();
	}

	UE_LOG(LogSandbox, Log, TEXT("%s respawned as %s"), *GetNameSafe(PlayerController), *GetNameSafe(NewPawn));
}

void AWishCraftGameMode::RestartMatch()
{
	if (!HasAuthority())
	{
		return;
	}

	// Clear the gate first: RespawnPlayer refuses while it is set
	bMatchOver = false;

	if (AWishCraftGameState* WishGameState = GetGameState<AWishCraftGameState>())
	{
		WishGameState->ServerResetScores(MaxRounds);
	}

	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* PlayerController = It->Get())
		{
			RespawnPlayer(PlayerController);
		}
	}

	UE_LOG(LogSandbox, Log, TEXT("Rematch - scores cleared, everyone back in"));
}
