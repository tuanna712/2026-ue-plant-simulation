#include "SimDebugHUD.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/IConsoleManager.h"

#include "SimCameraRig.h"
#include "SimLockstepSubsystem.h"

namespace
{
	TAutoConsoleVariable<int32> CVarDebugOverlay(TEXT("sim.DebugOverlay"), 1, TEXT("1: draw the camera view with detections and ground truth"));

	const FLinearColor DetectionColor(0.1f, 1.f, 0.2f);
	const FLinearColor TruthColor(1.f, 0.85f, 0.1f);
}

FBox2D ASimDebugHUD::ImageBoxToScreen(const FVector4& Box, const FVector2D& Origin, double Scale)
{
	return FBox2D(Origin + FVector2D(Box.X, Box.Y) * Scale, Origin + FVector2D(Box.Z, Box.W) * Scale);
}

double ASimDebugHUD::FitScale(int32 ImageWidth, double ScreenWidth, double MaxFraction)
{
	return ImageWidth > 0 ? FMath::Min(1.0, ScreenWidth * MaxFraction / ImageWidth) : 1.0;
}

void ASimDebugHUD::DrawHUD()
{
	Super::DrawHUD();
	const USimLockstepSubsystem* Bridge = GetWorld() ? GetWorld()->GetSubsystem<USimLockstepSubsystem>() : nullptr;
	if (!Canvas || !Bridge || CVarDebugOverlay.GetValueOnGameThread() == 0)
	{
		return;
	}
	const ASimCameraRig* Rig = Bridge->GetRig();
	UTextureRenderTarget2D* Image = Rig && Rig->RgbCapture ? Rig->RgbCapture->TextureTarget.Get() : nullptr;
	const FVector2D Origin(Margin, Margin);
	double Bottom = Margin;
	if (Image)
	{
		const double Scale = FitScale(Image->SizeX, Canvas->ClipX);
		const FVector2D Size(Image->SizeX * Scale, Image->SizeY * Scale);
		DrawTextureSimple(Image, Origin.X, Origin.Y, Scale);
		DrawRect(FLinearColor(0, 0, 0, 0.6f), Origin.X - 1, Origin.Y + Size.Y, Size.X + 2, 22);
		Bottom = Origin.Y + Size.Y;

		auto Outline = [this](const FBox2D& R, const FLinearColor& Color, float Thickness)
		{
			DrawLine(R.Min.X, R.Min.Y, R.Max.X, R.Min.Y, Color, Thickness);
			DrawLine(R.Max.X, R.Min.Y, R.Max.X, R.Max.Y, Color, Thickness);
			DrawLine(R.Max.X, R.Max.Y, R.Min.X, R.Max.Y, Color, Thickness);
			DrawLine(R.Min.X, R.Max.Y, R.Min.X, R.Min.Y, Color, Thickness);
		};
		if (const FSimLockstep* Lockstep = Bridge->GetLockstep())
		{
			for (const FLesionGT& Truth : Lockstep->GetLastGroundTruth().Lesions)
			{
				Outline(ImageBoxToScreen(Truth.Box, Origin, Scale).ExpandBy(1.0), TruthColor, 1.f);
			}
			for (const FDetection& D : Lockstep->GetLastDetections().Detections)
			{
				const FBox2D R = ImageBoxToScreen(D.Box, Origin, Scale).ExpandBy(3.0);
				Outline(R, DetectionColor, 2.f);
				DrawText(FString::Printf(TEXT("%.2f"), D.Score), DetectionColor, R.Min.X, R.Min.Y - 14, GEngine->GetTinyFont());
			}
		}
	}

	FString Line = Bridge->GetStatus();
	if (const FSimLockstep* Lockstep = Bridge->GetLockstep())
	{
		Line = FString::Printf(TEXT("%s | frame %lld | day %d | acked %d | resends %d | detections %d | truth %d"),
			*Line, Lockstep->GetFrameId(), Lockstep->GetSimDay(), Lockstep->NumAcked(), Lockstep->NumResends(),
			Lockstep->GetLastDetections().Detections.Num(), Lockstep->GetLastGroundTruth().Lesions.Num());
	}
	DrawText(Line, FLinearColor::White, Origin.X + 4, Bottom + 3, GEngine->GetSmallFont());
}
