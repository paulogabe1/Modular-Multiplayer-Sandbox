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
	/** Edge of the atlas a caller that names no size gets, in pixels. Square, like the default sprite. */
	constexpr int32 DefaultAtlasSize = 512;

	/** Floor on an atlas edge, so a bad size handed in cannot produce a zero-sized render target. */
	constexpr int32 MinAtlasSize = 16;

	/** Glyph heights across the usable width at the uniform size. Tracks the font, unlike a pixel count. */
	constexpr float UniformLineEm = 9.f;

	/** Margin kept clear on each side of the atlas. */
	constexpr float AtlasPadding = 16.f;

	/** Material parameter that receives the painted string. Matches the M_TextSprite graph. */
	const TCHAR* TextTextureParameter = TEXT("TextTexture");

	/** Niagara user parameter that receives the per-spawn material instance. Bound by hand in NS_TextVfx. */
	const TCHAR* TextMaterialParameter = TEXT("User.TextMaterial");
}

UTextureRenderTarget2D* UTextVfxStatics::PaintText(UWorld* World, const FString& Text, const FLinearColor& Color,
	UFont* FontOverride, bool bBold, UTextureRenderTarget2D* ReuseTarget, int32 AtlasWidth, int32 AtlasHeight)
{
	if (!World || Text.IsEmpty())
	{
		return nullptr;
	}

	// A target handed in is one the caller keeps and repaints, so only a fresh one has to be set up.
	UTextureRenderTarget2D* RenderTarget = ReuseTarget;
	if (!RenderTarget)
	{
		RenderTarget = NewObject<UTextureRenderTarget2D>(GetTransientPackage());
		if (!RenderTarget)
		{
			return nullptr;
		}

			const int32 Width = FMath::Max(MinAtlasSize, AtlasWidth > 0 ? AtlasWidth : DefaultAtlasSize);
			const int32 Height = FMath::Max(MinAtlasSize, AtlasHeight > 0 ? AtlasHeight : DefaultAtlasSize);

		RenderTarget->RenderTargetFormat = RTF_RGBA8;
		RenderTarget->ClearColor = FLinearColor::Transparent;
		RenderTarget->bAutoGenerateMips = false;
		RenderTarget->InitAutoFormat(Width, Height);
		RenderTarget->UpdateResourceImmediate(true);
	}

	// Cleared before the draw: a target that is repainted would otherwise stack the new string over the old one.
	UKismetRenderingLibrary::ClearRenderTarget2D(World, RenderTarget, FLinearColor::Transparent);

	// A caller that brings its own face (a damage number, a nameplate) wins over the project's one.
	UFont* Font = FontOverride ? FontOverride : URecipeSettings::GetTextFont();

	UCanvas* Canvas = nullptr;
	FVector2D CanvasSize = FVector2D::ZeroVector;
	FDrawToRenderTargetContext Context;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(World, RenderTarget, Canvas, CanvasSize, Context);

	if (Canvas && Font)
	{
		// At scale 1 a line is ~10px in a 512px atlas, which reads as nothing on the sprite. Every line gets the
		// same glyph height, shrunk only when the string would run past the edges. The height rule is measured
		// against the target's height, not its width, so a wide atlas does not inflate every glyph.
		const FVector2D BaseSize = Canvas->K2_TextSize(Font, Text, FVector2D(1.f, 1.f));
		const float UsableX = CanvasSize.X - AtlasPadding * 2.f;
		const float UsableY = CanvasSize.Y - AtlasPadding * 2.f;
		float Factor = 1.f;
		if (BaseSize.X > 0.f && BaseSize.Y > 0.f)
		{
			Factor = FMath::Min(UsableY / (BaseSize.Y * UniformLineEm), UsableX / BaseSize.X);
		}

		const FVector2D Scale(Factor, Factor);
		const FVector2D TextSize = Canvas->K2_TextSize(Font, Text, Scale);
		const FVector2D Position = (CanvasSize - TextSize) * 0.5f;

		// Bold is a weight, and a Runtime font carries one face, so the line is stamped a ring of offsets
		// around its centre instead: every stroke thickens by the same fraction of the glyph height, and the
		// offsets cancel so the label stays centred. One draw when it is not bold.
		const float Weight = bBold ? FMath::Max(1.f, TextSize.Y * 0.03f) : 0.f;
		const FVector2D Stamps[] =
		{
			FVector2D::ZeroVector,
			FVector2D(Weight, Weight),
			FVector2D(-Weight, Weight),
			FVector2D(Weight, -Weight),
			FVector2D(-Weight, -Weight)
		};
		const int32 StampCount = bBold ? UE_ARRAY_COUNT(Stamps) : 1;

		for (int32 Stamp = 0; Stamp < StampCount; ++Stamp)
		{
			Canvas->K2_DrawText(Font, Text, Position + Stamps[Stamp], Scale, Color,
				/*Kerning*/ 1.f,
				/*ShadowColor*/ FLinearColor::Transparent,
				/*ShadowOffset*/ FVector2D::ZeroVector,
				/*bCentreX*/ false,
				/*bCentreY*/ false,
				/*bOutlined*/ false,
				/*OutlineColor*/ FLinearColor::Transparent);
		}
	}
	else
	{
		UE_LOG(LogRecipe, Warning, TEXT("Text VFX could not be painted: no canvas for the render target."));
	}

	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(World, Context);

	return RenderTarget;
}

UNiagaraComponent* UTextVfxStatics::SpawnText(UWorld* World, const FString& Text, const FVector& Location,
	const FLinearColor& Color, UFont* FontOverride, bool bBold)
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

	UTextureRenderTarget2D* Atlas = PaintText(World, Text, Color, FontOverride, bBold);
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

void UTextVfxStatics::RepaintText(UWorld* World, UTextureRenderTarget2D* Target, const FString& Text,
	const FLinearColor& Color, UFont* FontOverride, bool bBold)
{
	if (!Target)
	{
		return;
	}

	PaintText(World, Text, Color, FontOverride, bBold, Target);
}

UNiagaraComponent* UTextVfxStatics::SpawnLiveText(UWorld* World, UNiagaraSystem* EffectOverride,
	const FString& Text, const FVector& Location, const FLinearColor& Color, UFont* FontOverride, bool bBold,
	UTextureRenderTarget2D*& OutAtlas, int32 AtlasWidth, int32 AtlasHeight)
{
	OutAtlas = nullptr;

	UNiagaraSystem* TextEffect = EffectOverride ? EffectOverride : URecipeSettings::GetTextEffect();
	if (!World || !TextEffect)
	{
		return nullptr;
	}

	UMaterialInterface* BaseMaterial = URecipeSettings::GetTextMaterial();
	if (!BaseMaterial)
	{
		return nullptr;
	}

	UTextureRenderTarget2D* Atlas = PaintText(World, Text, Color, FontOverride, bBold, nullptr, AtlasWidth, AtlasHeight);
	if (!Atlas)
	{
		return nullptr;
	}

	UMaterialInstanceDynamic* TextMaterial = UMaterialInstanceDynamic::Create(BaseMaterial, World);
	if (!TextMaterial)
	{
		return nullptr;
	}

	TextMaterial->SetTextureParameterValue(TextTextureParameter, Atlas);

	// Unlike SpawnText, the system is left alive: the caller keeps the number up, repaints its atlas as more damage
	// lands, and destroys the component itself once the number has faded out.
	UNiagaraComponent* Component = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
		World, TextEffect, Location, FRotator::ZeroRotator, FVector(1.f),
		/*bAutoDestroy*/ false, /*bAutoActivate*/ true);

	if (!Component)
	{
		return nullptr;
	}

	Component->SetVariableMaterial(TextMaterialParameter, TextMaterial);

	OutAtlas = Atlas;

	return Component;
}
