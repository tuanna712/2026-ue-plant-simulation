#include "SimCameraRig.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "TextureResource.h"

DEFINE_LOG_CATEGORY_STATIC(LogSimCamera, Log, All);

namespace
{
	USceneCaptureComponent2D* MakeCapture(AActor* Owner, const TCHAR* Name, USceneComponent* Parent, ESceneCaptureSource Source)
	{
		USceneCaptureComponent2D* Capture = Owner->CreateDefaultSubobject<USceneCaptureComponent2D>(Name);
		Capture->SetupAttachment(Parent);
		Capture->CaptureSource = Source;
		Capture->bCaptureEveryFrame = false;
		Capture->bCaptureOnMovement = false;
		// A single on-demand capture has no history to blend: temporal AA would add sub-pixel jitter.
		Capture->ShowFlags.SetTemporalAA(false);
		Capture->ShowFlags.SetMotionBlur(false);
		// Render at the target size: an upscale after the tonemapper would blur depth edges and blend stencil ids.
		Capture->ShowFlags.SetScreenPercentage(false);
		return Capture;
	}

	UTextureRenderTarget2D* EnsureTarget(UObject* Outer, UTextureRenderTarget2D* Target, ETextureRenderTargetFormat Format, int32 Width, int32 Height)
	{
		if (Target && Target->SizeX == Width && Target->SizeY == Height && Target->RenderTargetFormat == Format)
		{
			return Target;
		}
		Target = NewObject<UTextureRenderTarget2D>(Outer, NAME_None, RF_Transient);
		Target->RenderTargetFormat = Format;
		Target->ClearColor = FLinearColor::Black;
		Target->InitAutoFormat(Width, Height);
		Target->UpdateResourceImmediate(true);
		return Target;
	}
}

ASimCameraRig::ASimCameraRig()
{
	PrimaryActorTick.bCanEverTick = false;
	Body = CreateDefaultSubobject<USceneComponent>(TEXT("Body"));
	SetRootComponent(Body);
	RgbCapture = MakeCapture(this, TEXT("RgbCapture"), Body, SCS_FinalColorLDR);
	DepthCapture = MakeCapture(this, TEXT("DepthCapture"), Body, SCS_SceneDepth);
	StencilCapture = MakeCapture(this, TEXT("StencilCapture"), Body, SCS_FinalColorHDR); // linear: no sRGB curve on the ids
	StencilMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/Game/GreenhouseSim/Camera/M_PP_StencilView.M_PP_StencilView")));
	// Lumen and exposure keep their state between frames, as in a running camera.
	RgbCapture->bAlwaysPersistRenderingState = true;
	// Post-process materials are only applied to views with a view state (UMaterialInterface::OverrideBlendableSettings).
	StencilCapture->bAlwaysPersistRenderingState = true;
	StencilCapture->ShowFlags.SetAntiAliasing(false); // ids must not blend at edges
}

void ASimCameraRig::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplySettings();
}

void ASimCameraRig::ApplySettings()
{
	for (USceneCaptureComponent2D* Capture : {RgbCapture.Get(), DepthCapture.Get(), StencilCapture.Get()})
	{
		Capture->FOVAngle = float(HorizontalFovDeg);
		Capture->SetRelativeTransform(FTransform::Identity); // depth aligned to RGB
	}
	FPostProcessSettings& Post = RgbCapture->PostProcessSettings;
	Post.bOverride_AutoExposureMethod = true;
	Post.AutoExposureMethod = AEM_Histogram;
	Post.bOverride_AutoExposureMinBrightness = true;
	Post.bOverride_AutoExposureMaxBrightness = true;
	Post.AutoExposureMinBrightness = ExposureEv100;
	Post.AutoExposureMaxBrightness = ExposureEv100;
	Post.bOverride_AutoExposureBias = true;
	Post.AutoExposureBias = 0.f;

	if (!FApp::CanEverRender())
	{
		return;
	}
	RgbTarget = EnsureTarget(this, RgbTarget, RTF_RGBA8_SRGB, ImageWidth, ImageHeight);
	DepthTarget = EnsureTarget(this, DepthTarget, RTF_R32f, ImageWidth, ImageHeight);
	RgbCapture->TextureTarget = RgbTarget;
	DepthCapture->TextureTarget = DepthTarget;

	UMaterialInterface* Stencil = bCaptureStencil ? StencilMaterial.LoadSynchronous() : nullptr;
	if (StencilCapture->PostProcessSettings.WeightedBlendables.Array.Num() == 0 || StencilCapture->PostProcessSettings.WeightedBlendables.Array[0].Object != Stencil)
	{
		bStencilMaterialReady = false;
	}
	if (bCaptureStencil && !Stencil)
	{
		UE_LOG(LogSimCamera, Warning, TEXT("Stencil material %s not found; no stencil image"), *StencilMaterial.ToString());
	}
	StencilCapture->PostProcessSettings.WeightedBlendables.Array.Reset();
	if (Stencil)
	{
		StencilCapture->PostProcessSettings.WeightedBlendables.Array.Add(FWeightedBlendable(1.f, Stencil));
		StencilTarget = EnsureTarget(this, StencilTarget, RTF_RGBA16f, ImageWidth, ImageHeight); // half float holds k / 255 exactly enough
		StencilCapture->TextureTarget = StencilTarget;
	}
	else
	{
		StencilCapture->TextureTarget = nullptr;
	}
}

void ASimCameraRig::DepthCmToMm(const TArray<FLinearColor>& DepthCm, double MaxDepthMm, TArray<uint16>& OutDepthMm)
{
	const double Max = FMath::Min(MaxDepthMm, 65535.0);
	OutDepthMm.SetNumUninitialized(DepthCm.Num());
	for (int32 I = 0; I < DepthCm.Num(); ++I)
	{
		const double Mm = double(DepthCm[I].R) * 10.0;
		OutDepthMm[I] = (Mm > 0.0 && Mm <= Max && FMath::IsFinite(Mm)) ? uint16(FMath::RoundToInt(Mm)) : 0;
	}
}

bool ASimCameraRig::StencilToIds(const TArray<FLinearColor>& Values, TArray<uint8>& OutIds)
{
	OutIds.SetNumUninitialized(Values.Num());
	for (int32 I = 0; I < Values.Num(); ++I)
	{
		const FLinearColor& V = Values[I];
		const float Scaled = V.R * 255.f;
		const int32 Id = FMath::RoundToInt(Scaled);
		// M_PP_StencilView writes the same k / 255 to R, G and B; anything else is not an id image.
		if (Id < 0 || Id > 255 || FMath::Abs(Scaled - Id) > 0.1f || FMath::Abs(V.G - V.R) > 1e-3f || FMath::Abs(V.B - V.R) > 1e-3f)
		{
			OutIds.Reset();
			return false;
		}
		OutIds[I] = uint8(Id);
	}
	return true;
}

FSimCapture ASimCameraRig::CaptureFrame(int32 FrameId)
{
	FSimCapture Out;
	Out.FrameId = FrameId;
	if (!FApp::CanEverRender())
	{
		UE_LOG(LogSimCamera, Error, TEXT("CaptureFrame needs a renderer (not -nullrhi)"));
		return Out;
	}
	const double Start = FPlatformTime::Seconds();
	ApplySettings();
	RgbCapture->CaptureScene();
	DepthCapture->CaptureScene();
	const bool bStencil = StencilCapture->TextureTarget != nullptr;
	if (bStencil && !bStencilMaterialReady)
	{
		// Uncooked runs compile a material's shaders on first use and draw the default (scene color) until then.
		StencilCapture->CaptureScene();
		FlushRenderingCommands();
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
		bStencilMaterialReady = true;
	}
	if (bStencil)
	{
		StencilCapture->CaptureScene();
	}

	TArray<FColor> Color;
	TArray<FLinearColor> Depth, StencilColor;
	FlushRenderingCommands();
	if (bStencil)
	{
		if (!StencilTarget->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(StencilColor) || StencilColor.Num() != ImageWidth * ImageHeight)
		{
			UE_LOG(LogSimCamera, Error, TEXT("CaptureFrame %d: stencil readback failed; frame has no stencil"), FrameId);
		}
		else if (!StencilToIds(StencilColor, Out.Stencil))
		{
			UE_LOG(LogSimCamera, Warning, TEXT("CaptureFrame %d: stencil image does not hold leaf ids (material not ready?); frame has no stencil"), FrameId);
		}
	}
	if (!RgbTarget->GameThread_GetRenderTargetResource()->ReadPixels(Color)
		|| !DepthTarget->GameThread_GetRenderTargetResource()->ReadLinearColorPixels(Depth)
		|| Color.Num() != ImageWidth * ImageHeight || Depth.Num() != ImageWidth * ImageHeight)
	{
		UE_LOG(LogSimCamera, Error, TEXT("CaptureFrame %d: readback failed"), FrameId);
		return Out;
	}
	Out.Rgb.SetNumUninitialized(Color.Num() * 3);
	for (int32 I = 0; I < Color.Num(); ++I)
	{
		Out.Rgb[3 * I] = Color[I].R;
		Out.Rgb[3 * I + 1] = Color[I].G;
		Out.Rgb[3 * I + 2] = Color[I].B;
	}
	DepthCmToMm(Depth, MaxDepthMm, Out.DepthMm);
	Out.RgbK = GetIntrinsics();
	Out.DepthK = Out.RgbK;
	FDepthNoise::Apply(DepthNoise, Out.DepthK, FrameId, Out.DepthMm);
	Out.UnrealPose = RgbCapture->GetComponentTransform();
	Out.OpticalPose = SimFrame::UnrealCameraToRosOptical(Out.UnrealPose);
	Out.CaptureMs = (FPlatformTime::Seconds() - Start) * 1000.0;
	return Out;
}
