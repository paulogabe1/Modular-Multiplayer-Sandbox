// Runtime-generated text drawn into a texture and shown as a Niagara billboard.
//
// Niagara has no text renderer, so a string typed while the game runs reaches the GPU as a texture. PaintText
// makes that texture and SpawnText puts it on a sprite; the pieces it paints with are project settings
// (Project Settings > Game > WishCraft Recipes), never paths written here.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "TextVfx.generated.h"

class UNiagaraComponent;
class UTextureRenderTarget2D;
class UFont;

UCLASS()
class UTextVfxStatics : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/**
	 * Draws Text into a transparent render target of AtlasWidth x AtlasHeight pixels, square 512 by default.
	 *
	 * Give AtlasSize the aspect of the sprite the string is shown on: the line is centred and fitted, so an
	 * atlas of the wrong shape stretches the glyphs on the quad and softens them. The size is also the paint
	 * resolution, so a sprite that fills more of the screen wants a bigger one.
	 *
	 * ReuseTarget paints into a target the caller already holds instead of making one, which is how a label whose
	 * string changes while it is up keeps a single atlas. The size is ignored then: the target already has one.
	 */
	UFUNCTION(BlueprintCallable, Category = "VFX|Text")
	static UTextureRenderTarget2D* PaintText(UWorld* World, const FString& Text, const FLinearColor& Color,
			UFont* FontOverride = nullptr, bool bBold = false, UTextureRenderTarget2D* ReuseTarget = nullptr,
			int32 AtlasWidth = 0, int32 AtlasHeight = 0);

	/**
	 * Shows Text at Location as a camera-facing billboard, in Color, drawn in FontOverride when one is given.
	 *
	 * bBold thickens every stroke; a Runtime font asset carries a single face, so there is no bold face to
	 * switch to and the weight is added when the string is painted.
	 *
	 * Returns the spawned component so a caller can move or destroy it. Null when no text effect is configured
	 * in Project Settings > Game > WishCraft Recipes, or when nothing could be painted (empty string, bare
	 * world).
	 */
	UFUNCTION(BlueprintCallable, Category = "VFX|Text")
	static UNiagaraComponent* SpawnText(UWorld* World, const FString& Text, const FVector& Location,
		const FLinearColor& Color = FLinearColor::White, UFont* FontOverride = nullptr, bool bBold = false);

	/**
	 * Repaints Text into a target PaintText made. A label that changes while it is up repaints its own atlas
	 * through this instead of allocating a render target per change.
	 */
	UFUNCTION(BlueprintCallable, Category = "VFX|Text")
	static void RepaintText(UWorld* World, UTextureRenderTarget2D* Target, const FString& Text,
		const FLinearColor& Color, UFont* FontOverride = nullptr, bool bBold = false);

	/**
	 * SpawnText's billboard, kept up until the caller destroys it, with the atlas it painted into handed back so
	 * the string can be repainted. EffectOverride picks the system shown; empty uses the project's text effect.
	 * AtlasWidth and AtlasHeight shape and size that atlas, so they should match the effect's sprite.
	 *
	 * OutAtlas is null when the spawn failed, which is the same condition the null return reports.
	 */
	UFUNCTION(BlueprintCallable, Category = "VFX|Text")
	static UNiagaraComponent* SpawnLiveText(UWorld* World, UNiagaraSystem* EffectOverride, const FString& Text,
		const FVector& Location, const FLinearColor& Color, UFont* FontOverride, bool bBold,
			UTextureRenderTarget2D*& OutAtlas, int32 AtlasWidth = 0, int32 AtlasHeight = 0);
};
