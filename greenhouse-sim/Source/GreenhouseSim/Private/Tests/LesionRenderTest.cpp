#if WITH_DEV_AUTOMATION_TESTS

#include "AssetCompilingManager.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "LesionManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlantConfig.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "SimTestWorld.h"
#include "TextureResource.h"

using namespace GreenhouseSimTests;

namespace
{
	TArray<FColor> ReadPixels(UTextureRenderTarget2D* Target)
	{
		FlushRenderingCommands();
		TArray<FColor> Pixels;
		Target->GameThread_GetRenderTargetResource()->ReadPixels(Pixels);
		return Pixels;
	}

	void SavePng(const FString& Path, int32 Width, int32 Height, const TArray<FColor>& Pixels)
	{
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(Width, Height, TArrayView64<const FColor>(Pixels.GetData(), Pixels.Num()), Png);
		FFileHelper::SaveArrayToFile(Png, *Path);
	}

	void FinishCompiling()
	{
#if WITH_EDITOR
		FAssetCompilingManager::Get().FinishAllCompilation();
#endif
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
	}

	bool IsLesionColor(const FColor& C) { return C.R > C.G + 20; } // brown or dark ring; leaf green and halo fail
}

/**
 * Needs a renderer (run without -nullrhi): draws lesions on a leaflet with the real stamps and M_Leaf, checks the
 * render target, captures base color, checks the ground-truth box against the lesion pixels, and writes
 * Saved/LesionRenderCheck/{capture,leaflet}.png and gt.txt for a look.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLesionRenderTest, "GreenhouseSim.Lesions.RenderCheck", TestFlags)
bool FLesionRenderTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (-nullrhi)"));
		return true;
	}
	FTestWorld TestWorld;
	UPlantConfig* Config = LoadObject<UPlantConfig>(nullptr, TEXT("/Game/GreenhouseSim/Core/DA_PlantConfig.DA_PlantConfig"));
	if (!TestNotNull(TEXT("DA_PlantConfig"), Config))
	{
		return false;
	}
	ATomatoPlant* Plant = TestWorld.World->SpawnActorDeferred<ATomatoPlant>(ATomatoPlant::StaticClass(), FTransform::Identity);
	Plant->Config = Config;
	Plant->FinishSpawning(FTransform::Identity);

	ALesionManager* Manager = TestWorld.World->SpawnActor<ALesionManager>();
	for (int32 Index = 1; Index < 100; ++Index)
	{
		UTexture2D* Stamp = LoadObject<UTexture2D>(nullptr, *FString::Printf(TEXT("/Game/GreenhouseSim/Lesions/T_LesionStamp_%02d_A.T_LesionStamp_%02d_A"), Index, Index));
		if (!Stamp)
		{
			break;
		}
		Manager->Stamps.Add(Stamp);
	}
	TestTrue(TEXT("stamps loaded"), Manager->Stamps.Num() > 0);
	FinishCompiling();

	const int32 Leaf = 20;
	FDayStateMsg Day;
	FLesionState Active;
	Active.LesionId = 1; Active.LeafId = Leaf; Active.Uv = FVector2D(0.5, 0.5); Active.RadiusMm = 6.f; Active.Stage = ELesionStage::Active;
	FLesionState Controlled = Active;
	Controlled.LesionId = 2; Controlled.Uv = FVector2D(0.15, 0.3); Controlled.RadiusMm = 3.f; Controlled.Stage = ELesionStage::Controlled;
	Day.Lesions = {Active, Controlled};
	Manager->ApplyDayState(Day);

	// Render target: opaque at the active lesion's centre, empty far from both lesions, controlled one darker.
	UTextureRenderTarget2D* LeafRT = Manager->GetLeafletRenderTarget(Leaf);
	if (!TestNotNull(TEXT("leaflet render target"), LeafRT))
	{
		return false;
	}
	const int32 N = LeafRT->SizeX;
	const TArray<FColor> RtPixels = ReadPixels(LeafRT);
	const FColor Centre = RtPixels[(N / 2) * N + N / 2];
	const FColor Empty = RtPixels[(N - 5) * N + (N - 5)];
	const FColor Dried = RtPixels[int32(0.3 * N) * N + int32(0.15 * N)];
	TestTrue(FString::Printf(TEXT("lesion opaque at centre (a=%d)"), Centre.A), Centre.A > 200);
	TestEqual(TEXT("transparent far away"), int32(Empty.A), 0);
	TestTrue(FString::Printf(TEXT("controlled lesion drawn (a=%d)"), Dried.A), Dried.A > 200);
	TestTrue(TEXT("controlled lesion darker"), Dried.R + Dried.G + Dried.B < Centre.R + Centre.G + Centre.B);

	// Capture base color 20 cm in front of the active lesion.
	FVector Point, Normal;
	Plant->LeafletWorldPoint(Leaf, Active.Uv, Point, &Normal);
	const FVector CameraPos = Point + Normal * 20.0;
	ASceneCapture2D* Camera = TestWorld.World->SpawnActor<ASceneCapture2D>(CameraPos, FRotationMatrix::MakeFromX(Point - CameraPos).Rotator());
	USceneCaptureComponent2D* Capture = Camera->GetCaptureComponent2D();
	UTextureRenderTarget2D* Image = NewObject<UTextureRenderTarget2D>();
	Image->RenderTargetFormat = RTF_RGBA8_SRGB;
	Image->InitAutoFormat(848, 480);
	Image->UpdateResourceImmediate(true);
	Capture->TextureTarget = Image;
	Capture->CaptureSource = SCS_BaseColor;
	Capture->FOVAngle = 69.f;
	Capture->bCaptureEveryFrame = false;
	Capture->CaptureScene();
	const TArray<FColor> Pixels = ReadPixels(Image);
	const TArray<FLesionGT> Gt = Manager->ComputeGroundTruth(Capture);

	const FString Dir = FPaths::ProjectSavedDir() / TEXT("LesionRenderCheck");
	IFileManager::Get().MakeDirectory(*Dir, true);
	SavePng(Dir / TEXT("capture.png"), 848, 480, Pixels);
	SavePng(Dir / TEXT("leaflet.png"), N, N, RtPixels);
	FString GtText;
	for (const FLesionGT& G : Gt)
	{
		GtText += FString::Printf(TEXT("%d %.1f %.1f %.1f %.1f %d\n"), G.LesionId, G.Box.X, G.Box.Y, G.Box.Z, G.Box.W, G.SizePx);
	}
	FFileHelper::SaveStringToFile(GtText, *(Dir / TEXT("gt.txt")));

	const FLesionGT* A = Gt.FindByPredicate([](const FLesionGT& G) { return G.LesionId == 1; });
	if (!TestNotNull(TEXT("active lesion in ground truth"), A))
	{
		return false;
	}
	TestTrue(TEXT("lesion color at the image centre"), IsLesionColor(Pixels[240 * 848 + 424]));
	// Lesion pixels near the GT box (box grown by half its size) and their bounding box.
	const double W = A->Box.Z - A->Box.X, H = A->Box.W - A->Box.Y;
	const int32 X0 = FMath::Max(0, int32(A->Box.X - W / 2)), X1 = FMath::Min(847, int32(A->Box.Z + W / 2));
	const int32 Y0 = FMath::Max(0, int32(A->Box.Y - H / 2)), Y1 = FMath::Min(479, int32(A->Box.W + H / 2));
	FBox2D Seen(ForceInit);
	int32 Count = 0;
	for (int32 Y = Y0; Y <= Y1; ++Y)
	{
		for (int32 X = X0; X <= X1; ++X)
		{
			if (IsLesionColor(Pixels[Y * 848 + X]))
			{
				Seen += FVector2D(X, Y);
				++Count;
			}
		}
	}
	const FBox2D GtBox(FVector2D(A->Box.X, A->Box.Y), FVector2D(A->Box.Z, A->Box.W));
	const FBox2D Overlap = GtBox.Overlap(Seen);
	const double Inter = Overlap.bIsValid ? Overlap.GetArea() : 0.0;
	const double IoU = Inter / (GtBox.GetArea() + Seen.GetArea() - Inter);
	Note(*this, FString::Printf(TEXT("GT box %s, lesion pixels box %s, IoU %.2f, size %d vs %d pixels"), *GtBox.ToString(), *Seen.ToString(), IoU, A->SizePx, Count));
	TestTrue(FString::Printf(TEXT("GT box matches the drawn lesion (IoU %.2f)"), IoU), IoU > 0.6);
	TestTrue(FString::Printf(TEXT("size_px %d near lesion pixels %d"), A->SizePx, Count), A->SizePx > Count * 0.6 && A->SizePx < Count * 1.6);
	return true;
}

#endif
