// Runtime-generated text drawn into a texture and shown as a Niagara billboard.
//
// Niagara has no text renderer, so a string typed while the game runs has to reach the GPU as a texture.
// PaintText produces that texture and SpawnText puts it on a sprite; the pieces it paints with are project
// data (Project Settings > Game > WishCraft Recipes), never paths written here.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TextVfx.generated.h"

class UNiagaraComponent;
class UTextureRenderTarget2D;

UCLASS()
class UTextVfxStatics : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Draws Text into a transparent, square render target.
	 *
	 * Square on purpose: the system's sprite is square, so an atlas with the line centred in it keeps the
	 * glyphs' proportions whatever the string's length, and the material never has to know how long it is.
	 */
	UFUNCTION(BlueprintCallable, Category = "VFX|Text")
	static UTextureRenderTarget2D* PaintText(UWorld* World, const FString& Text, const FLinearColor& Color);

	/**
	 * Shows Text at Location as a camera-facing billboard, in Color.
	 *
	 * Returns the spawned component so a caller can move or destroy it. Null when no text effect is configured
	 * in Project Settings > Game > WishCraft Recipes, or when nothing could be painted (empty string, bare
	 * world).
	 */
	UFUNCTION(BlueprintCallable, Category = "VFX|Text")
	static UNiagaraComponent* SpawnText(UWorld* World, const FString& Text, const FVector& Location,
		const FLinearColor& Color = FLinearColor::White);
};
