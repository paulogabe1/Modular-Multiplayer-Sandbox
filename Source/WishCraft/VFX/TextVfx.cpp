// Copyright Epic Games, Inc. All Rights Reserved.

#include "VFX/TextVfx.h"

// LogRecipe, declared beside the recipe types it names.
#include "Abilities/RecipeTypes.h"

#include "Core/RecipeSettings.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"

namespace
{
	/** Edge of the square atlas, in pixels. One size for every string: the sprite is square, so a fixed atlas
	 *  keeps the glyphs' proportions whatever the line's length. */
	constexpr int32 TextAtlasSize = 512;

	/** Glyph heights across the usable width at the uniform size. Tracks the font, unlike a pixel count. */
	constexpr float UniformLineEm = 9.f;

	/** Margin kept clear on each side of the atlas. */
	constexpr float AtlasPadding = 16.f;

	/** Material parameter that receives the painted string. Matches the M_TextSprite graph. */
	const TCHAR* TextTextureParameter = TEXT("TextTexture");

	/** Niagara user parameter that receives the per-spawn material instance. Bound by hand in NS_TextVfx. */
	const TCHAR* TextMaterialParameter = TEXT("User.TextMaterial");
}

UTextureRenderTarget2D* UTextVfxStatics::PaintText(UWorld* World, const FString& Text, const FLinearColor& Color)
{
	if (!World || Text.IsEmpty())
	{
		return nullptr;
	}

	UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
	if (!RenderTarget)
	{
		return nullptr;
	}

	RenderTarget->RenderTargetFormat = RTF_RGBA8;
	RenderTarget->ClearColor = FLinearColor::Transparent;
	RenderTarget->bAutoGenerateMips = false;
	RenderTarget->InitAutoFormat(TextAtlasSize, TextAtlasSize);
	RenderTarget->UpdateResourceImmediate(true);

	UFont* Font = URecipeSettings::GetTextFont();

	UCanvas* Canvas = nullptr;
	FVector2D CanvasSize = FVector2D::ZeroVector;
	FDrawToRenderTargetContext Context;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(World, RenderTarget, Canvas, CanvasSize, Context);

	if (Canvas && Font)
	{
		// At scale 1 a line is ~10px in a 512px atlas, which reads as nothing on the sprite. Every label gets the
		// same glyph height, shrunk only when the string would run past the edges.
		const FVector2D BaseSize = Canvas->K2_TextSize(Font, Text, FVector2D(1.f, 1.f));
		const float Usable = CanvasSize.X - AtlasPadding * 2.f;
		float Factor = 1.f;
		if (BaseSize.X > 0.f && BaseSize.Y > 0.f)
		{
			Factor = FMath::Min(Usable / (BaseSize.Y * UniformLineEm), Usable / BaseSize.X);
		}

		const FVector2D Scale(Factor, Factor);
		const FVector2D TextSize = Canvas->K2_TextSize(Font, Text, Scale);
		const FVector2D Position = (CanvasSize - TextSize) * 0.5f;

		Canvas->K2_DrawText(Font, Text, Position, Scale, Color,
			/*Kerning*/ 1.f,
			/*ShadowColor*/ FLinearColor::Transparent,
			/*ShadowOffset*/ FVector2D::ZeroVector,
			/*bCentreX*/ false,
			/*bCentreY*/ false,
			/*bOutlined*/ false,
			/*OutlineColor*/ FLinearColor::Transparent);
	}
	else
	{
		UE_LOG(LogRecipe, Warning, TEXT("Text VFX could not be painted: no canvas for the render target."));
	}

	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(World, Context);

	return RenderTarget;
}

UNiagaraComponent* UTextVfxStatics::SpawnText(UWorld* World, const FString& Text, const FVector& Location,
	const FLinearColor& Color)
{
	UNiagaraSystem* TextEffect = URecipeSettings::GetTextEffect();
	if (!World || !TextEffect)
	{
		return nullptr;
	}

	UMaterialInterface* BaseMaterial = URecipeSettings::GetTextMaterial();
	if (!BaseMaterial)
	{
		return nullptr;
	}

	UTextureRenderTarget2D* Atlas = PaintText(World, Text, Color);
	if (!Atlas)
	{
		return nullptr;
	}

	// One instance per spawn. The atlas is per-instance state, so two labels on screen at once must not
	// share a parameter, or the second would repaint the first.
	UMaterialInstanceDynamic* TextMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, World);
	if (!TextMaterial)
	{
		return nullptr;
	}

	TextMaterial->SetTextureParameterValue(TextTextureParameter, Atlas);

	UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		World, TextEffect, Location, FRotator::ZeroRotator, FVector(1.f),
		/*bAutoDestroy*/ true, /*bAutoActivate*/ true);

	if (!Component)
	{
		return nullptr;
	}

	// The system owns the sprite; the painted material reaches its renderer through this user parameter.
	// Material, not Object: Niagara matches a user parameter by name AND type, and an Object write to a Material
	// parameter is dropped without a warning.
	Component->SetVariableMaterial(TextMaterialParameter, TextMaterial);

	return Component;
}
