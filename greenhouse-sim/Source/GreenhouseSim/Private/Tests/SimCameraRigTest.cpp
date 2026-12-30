#if WITH_DEV_AUTOMATION_TESTS

#include "AssetCompilingManager.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/DirectionalLight.h"
#include "Engine/TextureRenderTarget2D.h"
#include "TextureResource.h"
#include "HAL/FileManager.h"
#include "Dom/JsonObject.h"
#include "ImageUtils.h"
#include "EngineUtils.h"
#include "Components/MeshComponent.h"
#include "GameFramework/Pawn.h"
#include "GreenhouseGameMode.h"
#include "GreenhouseScene.h"
#include "LeafRegistryLibrary.h"
#include "LesionManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "PlantConfig.h"
#include "PlantIdentityComponent.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ShaderCompiler.h"
#include "SimCameraRig.h"
#include "SimTestWorld.h"
#include "SprayRobot.h"
#include "RobotConfig.h"

using namespace GreenhouseSimTests;

namespace
{
	/** Unreal world direction of the ray through pixel position (U, V) (pixel-corner origin). */
	FVector PixelRay(const FSimCapture& Frame, double U, double V)
	{
		const FSimIntrinsics& K = Frame.RgbK;
		const FVector Local(1.0, (U - K.Cx) / K.Fx, -(V - K.Cy) / K.Fy); // X forward, Y right, Z up
		return Frame.UnrealPose.TransformVectorNoScale(Local).GetSafeNormal();
	}

	void SaveImages(const FString& Dir, const FSimCapture& Frame)
	{
		const int32 W = Frame.RgbK.Width, H = Frame.RgbK.Height;
		TArray<FColor> Rgb, Depth;
		uint16 Near = MAX_uint16, Far = 0;
		for (uint16 Z : Frame.DepthMm)
		{
			if (Z > 0) { Near = FMath::Min(Near, Z); Far = FMath::Max(Far, Z); }
		}
		for (int32 I = 0; I < W * H; ++I)
		{
			Rgb.Add(FColor(Frame.Rgb[3 * I], Frame.Rgb[3 * I + 1], Frame.Rgb[3 * I + 2]));
			const uint16 Z = Frame.DepthMm[I];
			const uint8 Shade = Z == 0 ? 0 : uint8(255 - 200 * (Z - Near) / FMath::Max(1, Far - Near));
			Depth.Add(FColor(Shade, Shade, Shade));
		}
		IFileManager::Get().MakeDirectory(*Dir, true);
		for (const TPair<const TCHAR*, TArray<FColor>*>& Image : {TPair<const TCHAR*, TArray<FColor>*>(TEXT("rgb.png"), &Rgb), TPair<const TCHAR*, TArray<FColor>*>(TEXT("depth.png"), &Depth)})
		{
			TArray64<uint8> Png;
			FImageUtils::PNGCompressImageArray(W, H, TArrayView64<const FColor>(Image.Value->GetData(), Image.Value->Num()), Png);
			FFileHelper::SaveArrayToFile(Png, *(Dir / Image.Key));
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDepthCmToMmTest, "GreenhouseSim.Camera.DepthCmToMm", TestFlags)
bool FDepthCmToMmTest::RunTest(const FString& Parameters)
{
	const TArray<FLinearColor> In = {FLinearColor(0, 0, 0), FLinearColor(-1, 0, 0), FLinearColor(20.04f, 0, 0), FLinearColor(999.9f, 0, 0),
		FLinearColor(1000.1f, 0, 0), FLinearColor(1e8f, 0, 0), FLinearColor(TNumericLimits<float>::Max() * 2.f, 0, 0)};
	TArray<uint16> Out;
	ASimCameraRig::DepthCmToMm(In, 10000.0, Out);
	TestEqual(TEXT("count"), Out.Num(), In.Num());
	TestEqual(TEXT("0 cm -> no depth"), int32(Out[0]), 0);
	TestEqual(TEXT("negative -> no depth"), int32(Out[1]), 0);
	TestEqual(TEXT("20.04 cm -> 200 mm"), int32(Out[2]), 200);
	TestEqual(TEXT("999.9 cm -> 9999 mm"), int32(Out[3]), 9999);
	TestEqual(TEXT("beyond 10 m -> no depth"), int32(Out[4]), 0);
	TestEqual(TEXT("sky -> no depth"), int32(Out[5]), 0);
	TestEqual(TEXT("infinity -> no depth"), int32(Out[6]), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStencilToIdsTest, "GreenhouseSim.Camera.StencilToIds", TestFlags)
bool FStencilToIdsTest::RunTest(const FString& Parameters)
{
	auto Grey = [](float V) { return FLinearColor(V, V, V, 1.f); };
	TArray<uint8> Ids;
	TestTrue(TEXT("k / 255 values are ids"), ASimCameraRig::StencilToIds({Grey(0.f), Grey(1.f / 255.f), Grey(20.f / 255.f), Grey(1.f)}, Ids));
	TestTrue(TEXT("ids decoded"), Ids == TArray<uint8>({0, 1, 20, 255}));
	TestFalse(TEXT("scene color (unequal channels) is rejected"), ASimCameraRig::StencilToIds({Grey(0.f), FLinearColor(0.18f, 0.14f, 0.09f)}, Ids));
	TestTrue(TEXT("rejected gives no ids"), Ids.Num() == 0);
	TestFalse(TEXT("a value between ids is rejected"), ASimCameraRig::StencilToIds({Grey(20.5f / 255.f)}, Ids));

	TArray<uint16> Combined;
	const TArray<uint8> LowBytes = {0, 1, 0, 255, 1}, HighBytes = {0, 0, 1, 255, 1};
	TestTrue(TEXT("two passes combine"), ASimCameraRig::CombineStencilBytes(LowBytes, &HighBytes, Combined));
	TestTrue(TEXT("combined ids"), Combined == TArray<uint16>({0, 1, 256, 65535, 257}));
	TestTrue(TEXT("one pass is the low byte"), ASimCameraRig::CombineStencilBytes(LowBytes, nullptr, Combined) && Combined == TArray<uint16>({0, 1, 0, 255, 1}));
	const TArray<uint8> Short = {0};
	TestFalse(TEXT("size mismatch rejected"), ASimCameraRig::CombineStencilBytes(LowBytes, &Short, Combined));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimCameraRigDefaultsTest, "GreenhouseSim.Camera.RigDefaults", TestFlags)
bool FSimCameraRigDefaultsTest::RunTest(const FString& Parameters)
{
	FTestWorld TestWorld;
	ASimCameraRig* Rig = TestWorld.World->SpawnActor<ASimCameraRig>(FVector(10, 20, 30), FRotator(-15, 40, 0));
	TestEqual(TEXT("RGB is final color"), int32(Rig->RgbCapture->CaptureSource.GetValue()), int32(SCS_FinalColorLDR));
	TestEqual(TEXT("depth is scene depth"), int32(Rig->DepthCapture->CaptureSource.GetValue()), int32(SCS_SceneDepth));
	TestTrue(TEXT("RGB and depth share one transform"), Rig->RgbCapture->GetComponentTransform().Equals(Rig->DepthCapture->GetComponentTransform(), 1e-6));
	TestEqual(TEXT("HFOV 69"), Rig->RgbCapture->FOVAngle, 69.f);
	const FSimIntrinsics K = Rig->GetIntrinsics();
	TestTrue(TEXT("848x480"), K.Width == 848 && K.Height == 480);
	TestTrue(TEXT("depth noise on by default (profile depth_noise: true)"), Rig->DepthNoise.bEnabled);
	return true;
}

/**
 * Step B3.4 (needs a renderer; run without -nullrhi): with noise off, pixels on a leaflet back-project
 * (depth + intrinsics + ROS optical pose) to within 3 mm of the leaflet surface found by a line trace through
 * the same pixel. Writes Saved/CameraRigCheck/{rgb,depth}.png.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimCameraBackProjectionTest, "GreenhouseSim.Camera.BackProjection", TestFlags)
bool FSimCameraBackProjectionTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (-nullrhi)"));
		return true;
	}
	FTestWorld TestWorld;
	UWorld* World = TestWorld.World;
	ATomatoPlant* Plant = TestWorld.SpawnPlant(0);
	ADirectionalLight* Sun = World->SpawnActor<ADirectionalLight>(FVector(0, 0, 500), FRotator(-50, 30, 0));
	Sun->GetComponent()->SetIntensity(6.f);
	FinishCompiling();

	// The largest leaflet, so the 33 x 33 pixel window at 30 cm stays on it.
	int32 Largest = 0;
	for (int32 Index = 1; Index < Plant->Placements.Num(); ++Index)
	{
		Largest = Plant->Placements[Index].LengthMm > Plant->Placements[Largest].LengthMm ? Index : Largest;
	}
	const int32 Leaf = Plant->Identity->Leaflets[Largest].LeafId;
	const FLeafletShape Shape = Plant->LeafletShape(Plant->Placements[Largest].OutlineIndex, Plant->Placements[Largest].LengthMm);
	FVector Point, Normal;
	if (!TestTrue(TEXT("leaflet point"), Plant->LeafletWorldPoint(Leaf, (Shape.TipUv + Shape.BaseUv) / 2, Point, &Normal)))
	{
		return false;
	}
	const FVector CameraPos = Point + Normal * 30.0;
	ASimCameraRig* Rig = World->SpawnActor<ASimCameraRig>(CameraPos, FRotationMatrix::MakeFromX(Point - CameraPos).Rotator());
	Rig->DepthNoise.bEnabled = false;
	FSimCapture Frame = Rig->CaptureFrame(1);
	Frame = Rig->CaptureFrame(2); // second frame: exposure and Lumen have settled
	if (!TestTrue(TEXT("capture is valid"), Frame.IsValid()))
	{
		return false;
	}
	Note(*this, FString::Printf(TEXT("capture %dx%d took %.1f ms"), Frame.RgbK.Width, Frame.RgbK.Height, Frame.CaptureMs));
	TestTrue(TEXT("optical pose at the camera, in meters"), Frame.OpticalPose.GetLocation().Equals(SimFrame::UnrealToRosPosition(CameraPos), 1e-6));

	FCollisionQueryParams Params(TEXT("BackProjection"), true);
	Params.AddIgnoredActor(Rig);
	const int32 W = Frame.RgbK.Width, H = Frame.RgbK.Height;
	auto Check = [&](int32 U, int32 V, double& OutErrorMm) -> bool
	{
		const FVector Ray = PixelRay(Frame, U + 0.5, V + 0.5);
		FHitResult Hit;
		const uint16 Z = Frame.DepthMm[V * W + U];
		if (!World->LineTraceSingleByChannel(Hit, CameraPos, CameraPos + Ray * 500.0, ECC_Visibility, Params)
			|| Plant->Identity->FindLeafId(Hit.GetComponent()) <= 0 || Z == 0)
		{
			return false;
		}
		const FVector Seen = Frame.OpticalPose.TransformPositionNoScale(Frame.DepthK.BackProject(U + 0.5, V + 0.5, Z / 1000.0));
		OutErrorMm = FVector::Dist(Seen, SimFrame::UnrealToRosPosition(Hit.ImpactPoint)) * 1000.0;
		return true;
	};

	double CentreError = 0.0;
	if (!TestTrue(TEXT("centre pixel sees the leaflet"), Check(W / 2, H / 2, CentreError)))
	{
		return false;
	}
	TArray<double> Errors;
	for (int32 V = H / 2 - 16; V <= H / 2 + 16; V += 4)
	{
		for (int32 U = W / 2 - 16; U <= W / 2 + 16; U += 4)
		{
			double Error = 0.0;
			if (Check(U, V, Error))
			{
				Errors.Add(Error);
			}
		}
	}
	Errors.Sort();
	const double Worst = Errors.Num() ? Errors.Last() : 0.0;
	Note(*this, FString::Printf(TEXT("back-projection error: centre %.2f mm, %d pixels median %.2f mm, worst %.2f mm (camera 30 cm away)"),
		CentreError, Errors.Num(), Errors.Num() ? Errors[Errors.Num() / 2] : 0.0, Worst));
	TestTrue(FString::Printf(TEXT("centre within 3 mm (%.2f)"), CentreError), CentreError < 3.0);
	TestTrue(TEXT("most window pixels checked"), Errors.Num() >= 70);
	TestTrue(FString::Printf(TEXT("window within 3 mm (worst %.2f)"), Worst), Worst < 3.0);

	// Pixels whose ray hits nothing have no depth.
	int32 Misses = 0, MissesWithDepth = 0;
	for (int32 V = 0; V < H; V += 8)
	{
		for (int32 U = 0; U < W; U += 8)
		{
			FHitResult Hit;
			if (!World->LineTraceSingleByChannel(Hit, CameraPos, CameraPos + PixelRay(Frame, U + 0.5, V + 0.5) * 2000.0, ECC_Visibility, Params))
			{
				++Misses;
				MissesWithDepth += Frame.DepthMm[V * W + U] != 0;
			}
		}
	}
	Note(*this, FString::Printf(TEXT("%d of %d empty-ray pixels have depth"), MissesWithDepth, Misses));
	TestTrue(TEXT("some rays see the sky"), Misses > 100);
	TestTrue(TEXT("empty rays have no depth (1% edge slack)"), MissesWithDepth <= Misses / 100);

	// RGB: the leaflet is green and neither black nor blown out at the fixed exposure.
	const int32 C = 3 * ((H / 2) * W + W / 2);
	const uint8 R = Frame.Rgb[C], G = Frame.Rgb[C + 1], B = Frame.Rgb[C + 2];
	Note(*this, FString::Printf(TEXT("RGB at the centre: %d %d %d (EV100 %.1f)"), R, G, B, Rig->ExposureEv100));
	TestTrue(TEXT("leaflet looks green"), G > R && G > B);
	TestTrue(TEXT("exposure neither black nor saturated"), G > 30 && G < 250);
	SaveImages(FPaths::ProjectSavedDir() / TEXT("CameraRigCheck"), Frame);

	// Noise on: centre depth stays within 5 sigma; a few grazing pixels may drop out.
	Rig->DepthNoise.bEnabled = true;
	const FSimCapture Noisy = Rig->CaptureFrame(3);
	const double Clean = Frame.DepthMm[(H / 2) * W + W / 2];
	const double Sigma = FDepthNoise::SigmaMm(Rig->DepthNoise, Clean, W);
	const int32 NoisyCentre = Noisy.DepthMm[(H / 2) * W + W / 2];
	Note(*this, FString::Printf(TEXT("noise on: centre %d mm vs %.0f mm clean (sigma %.2f mm)"), NoisyCentre, Clean, Sigma));
	TestTrue(TEXT("noisy centre near the clean depth"), FMath::Abs(NoisyCentre - Clean) <= 5.0 * Sigma + 1.0);
	TestTrue(TEXT("noise changes the depth image"), Noisy.DepthMm != Frame.DepthMm);
	return true;
}

/**
 * Step B1.7 (needs a renderer): the stencil image holds each pixel's leaf id. Pixels are sampled on two plants;
 * where a line trace through the pixel hits a leaflet, the stencil equals that leaflet's leaf_id in
 * greenhouse-edge/config/leaf_ids.json (found by plant and name); elsewhere it is 0.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimCameraStencilTest, "GreenhouseSim.Camera.StencilMatchesLeafRegistry", TestFlags)
bool FSimCameraStencilTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (-nullrhi)"));
		return true;
	}
	// leaf_ids.json: (plant_id, name) -> leaf_id.
	FString Text;
	TSharedPtr<FJsonObject> Json;
	const TArray<TSharedPtr<FJsonValue>>* Leaves = nullptr;
	if (!TestTrue(TEXT("leaf_ids.json readable"), FFileHelper::LoadFileToString(Text, *ULeafRegistryLibrary::DefaultExportPath())
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json && Json->TryGetArrayField(TEXT("leaves"), Leaves)))
	{
		return false;
	}
	TMap<FString, int32> Registry;
	for (const TSharedPtr<FJsonValue>& Leaf : *Leaves)
	{
		const TSharedPtr<FJsonObject> Entry = Leaf->AsObject();
		Registry.Add(FString::Printf(TEXT("%d/%s"), Entry->GetIntegerField(TEXT("plant_id")), *Entry->GetStringField(TEXT("name"))), Entry->GetIntegerField(TEXT("leaf_id")));
	}

	FTestWorld TestWorld;
	UWorld* World = TestWorld.World;
	TArray<ATomatoPlant*> Plants = {TestWorld.SpawnPlant(0, FVector(0, 0, 0)), TestWorld.SpawnPlant(1, FVector(0, 50, 0))};
	FinishCompiling();
	const FVector CameraPos(-75, 25, 45);
	ASimCameraRig* Rig = World->SpawnActor<ASimCameraRig>(CameraPos, FRotationMatrix::MakeFromX(FVector(0, 25, 45) - CameraPos).Rotator());
	Rig->DepthNoise.bEnabled = false;
	const FSimCapture Frame = Rig->CaptureFrame(1); // the first capture must already carry ids
	if (!TestTrue(TEXT("capture with stencil"), Frame.IsValid() && Frame.Stencil.Num() == Frame.RgbK.Width * Frame.RgbK.Height))
	{
		return false;
	}

	FCollisionQueryParams Params(TEXT("StencilCheck"), true);
	Params.AddIgnoredActor(Rig);
	const int32 W = Frame.RgbK.Width, H = Frame.RgbK.Height;
	int32 Samples = 0, Matches = 0, LeafSamples = 0, LeafMatches = 0, MissingFromRegistry = 0;
	TSet<int32> SeenIds;
	TMap<FString, int32> Mismatches;
	for (int32 V = 2; V < H; V += 4)
	{
		for (int32 U = 2; U < W; U += 4)
		{
			int32 Expected = 0;
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, CameraPos, CameraPos + PixelRay(Frame, U + 0.5, V + 0.5) * 500.0, ECC_Visibility, Params))
			{
				for (const ATomatoPlant* Plant : Plants)
				{
					const FLeafletInfo* Info = Plant->Identity->Leaflets.FindByPredicate([&](const FLeafletInfo& L) { return L.Component == Hit.GetComponent(); });
					if (Info)
					{
						const int32* Id = Registry.Find(FString::Printf(TEXT("%d/%s"), Plant->GetPlantId(), *Info->Name));
						MissingFromRegistry += Id == nullptr;
						Expected = Id ? *Id : -1;
					}
				}
			}
			const int32 Actual = Frame.Stencil[V * W + U];
			if (Actual != Expected)
			{
				const FString Kind = Expected == 0 ? TEXT("id where trace sees no leaflet") : Actual == 0 ? TEXT("0 where trace sees a leaflet") : TEXT("other leaflet");
				const FString HitName = Hit.GetComponent() ? Hit.GetComponent()->GetName() : TEXT("none");
				Mismatches.FindOrAdd(Kind)++;
				if (Mismatches[Kind] <= 3)
				{
					Note(*this, FString::Printf(TEXT("mismatch (%s): px %d,%d expected %d actual %d trace hit %s at %.1f cm, depth %d mm"), *Kind, U, V, Expected, Actual, *HitName, Hit.bBlockingHit ? Hit.Distance : -1.0, Frame.DepthMm[V * W + U]));
				}
			}
			++Samples;
			Matches += Actual == Expected;
			if (Expected != 0)
			{
				++LeafSamples;
				LeafMatches += Actual == Expected;
				if (Actual == Expected)
				{
					SeenIds.Add(Actual);
				}
			}
		}
	}
	for (const TPair<FString, int32>& Pair : Mismatches)
	{
		Note(*this, FString::Printf(TEXT("mismatches, %s: %d"), *Pair.Key, Pair.Value));
	}
	TMap<int32, int32> Histogram;
	for (uint16 Id : Frame.Stencil)
	{
		Histogram.FindOrAdd(Id)++;
	}
	Histogram.ValueSort(TGreater<int32>());
	FString Common;
	int32 Shown = 0;
	for (const TPair<int32, int32>& Pair : Histogram)
	{
		if (Shown++ < 6)
		{
			Common += FString::Printf(TEXT(" %d:%d"), Pair.Key, Pair.Value);
		}
	}
	Note(*this, FString::Printf(TEXT("stencil values (value:pixels, most common first):%s; %d distinct"), *Common, Histogram.Num()));
	Note(*this, FString::Printf(TEXT("stencil: %d/%d samples match (%d/%d on leaflets), %d leaf ids seen"), Matches, Samples, LeafMatches, LeafSamples, SeenIds.Num()));
	TestEqual(TEXT("every traced leaflet is in leaf_ids.json"), MissingFromRegistry, 0);
	TestTrue(TEXT("many leaflets in view"), SeenIds.Num() >= 15);
	const TArray<int32> Ids = SeenIds.Array();
	TestTrue(TEXT("ids from both plants"), Ids.ContainsByPredicate([](int32 Id) { return Id <= 20; }) && Ids.ContainsByPredicate([](int32 Id) { return Id > 20; }));
	TestTrue(TEXT("leaflet pixels carry their leaf id (2% edge slack)"), LeafMatches >= 0.98 * LeafSamples);
	TestTrue(TEXT("all samples agree (1% edge slack)"), Matches >= 0.99 * Samples);

	// A colored view for a look: each leaf id gets a hue.
	TArray<FColor> View;
	for (uint16 Id : Frame.Stencil)
	{
		View.Add(Id == 0 ? FColor::Black : FLinearColor::MakeFromHSV8(uint8(Id * 47), 200, 255).ToFColor(true));
	}
	const FString Dir = FPaths::ProjectSavedDir() / TEXT("CameraRigCheck");
	IFileManager::Get().MakeDirectory(*Dir, true);
	TArray64<uint8> Png;
	FImageUtils::PNGCompressImageArray(W, H, TArrayView64<const FColor>(View.GetData(), View.Num()), Png);
	FFileHelper::SaveArrayToFile(Png, *(Dir / TEXT("stencil.png")));
	SaveImages(Dir / TEXT("StencilScene"), Frame);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimCameraStencilAbove255Test, "GreenhouseSim.Camera.StencilIdsAbove255", TestFlags)
bool FSimCameraStencilAbove255Test::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (-nullrhi)"));
		return true;
	}
	// Same view as StencilMatchesLeafRegistry. Plant 0 has ids below 256, plant 1 ids from 401 (two stencil passes).
	FTestWorld TestWorld;
	UWorld* World = TestWorld.World;
	TArray<ATomatoPlant*> Plants = {TestWorld.SpawnPlant(0, FVector(0, 0, 0)), TestWorld.SpawnPlant(1, FVector(0, 50, 0))};
	FinishCompiling();
	const FVector CameraPos(-75, 25, 45);
	ASimCameraRig* Rig = World->SpawnActor<ASimCameraRig>(CameraPos, FRotationMatrix::MakeFromX(FVector(0, 25, 45) - CameraPos).Rotator());
	Rig->DepthNoise.bEnabled = false;
	const FSimCapture Frame = Rig->CaptureFrame(1);
	if (!TestTrue(TEXT("capture with stencil"), Frame.IsValid() && Frame.Stencil.Num() == Frame.RgbK.Width * Frame.RgbK.Height))
	{
		return false;
	}
	Note(*this, FString::Printf(TEXT("capture with two stencil passes took %.1f ms"), Frame.CaptureMs));

	FCollisionQueryParams Params(TEXT("StencilAbove255"), true);
	Params.AddIgnoredActor(Rig);
	const int32 W = Frame.RgbK.Width, H = Frame.RgbK.Height;
	int32 Samples = 0, Matches = 0, LeafSamples = 0, LeafMatches = 0;
	TSet<int32> SeenIds;
	for (int32 V = 2; V < H; V += 4)
	{
		for (int32 U = 2; U < W; U += 4)
		{
			int32 Expected = 0;
			FHitResult Hit;
			if (World->LineTraceSingleByChannel(Hit, CameraPos, CameraPos + PixelRay(Frame, U + 0.5, V + 0.5) * 500.0, ECC_Visibility, Params))
			{
				for (const ATomatoPlant* Plant : Plants)
				{
					Expected = FMath::Max(Expected, Plant->Identity->FindLeafId(Hit.GetComponent()));
				}
			}
			const int32 Actual = Frame.Stencil[V * W + U];
			++Samples;
			Matches += Actual == Expected;
			if (Expected != 0)
			{
				++LeafSamples;
				LeafMatches += Actual == Expected;
				if (Actual == Expected)
				{
					SeenIds.Add(Actual);
				}
			}
		}
	}
	Note(*this, FString::Printf(TEXT("ids above 255: %d/%d samples match (%d/%d on leaflets), %d leaf ids seen"), Matches, Samples, LeafMatches, LeafSamples, SeenIds.Num()));
	const TArray<int32> Ids = SeenIds.Array();
	TestTrue(TEXT("many leaflets in view"), SeenIds.Num() >= 15);
	TestTrue(TEXT("ids below and above 255 seen"), Ids.ContainsByPredicate([](int32 Id) { return Id <= 255; }) && Ids.ContainsByPredicate([](int32 Id) { return Id > 256; }));
	TestTrue(TEXT("leaflet pixels carry their leaf id (2% edge slack)"), LeafMatches >= 0.98 * LeafSamples);
	TestTrue(TEXT("all samples agree (1% edge slack)"), Matches >= 0.99 * Samples);

	bool bRestored = true;
	for (const ATomatoPlant* Plant : Plants)
	{
		for (const FLeafletInfo& Info : Plant->Identity->Leaflets)
		{
			bRestored &= Info.Component->CustomDepthStencilValue == (Info.LeafId & 0xFF);
		}
	}
	TestTrue(TEXT("leaflets back on their low byte after the capture"), bRestored);

	// A lone small plant 0 (8 leaves: under 256 leaflets) needs only one pass. Default plants have more since B1b.9.
	FTestWorld SmallWorld;
	UPlantConfig* SmallConfig = NewObject<UPlantConfig>();
	SmallConfig->LeafCount = 8;
	ATomatoPlant* Small = SmallWorld.World->SpawnActor<ATomatoPlant>();
	Small->Config = SmallConfig;
	Small->SetPlantId(0);
	TestEqual(TEXT("small level: max id = leaflet count"), UPlantIdentityComponent::MaxLeafIdInWorld(SmallWorld.World), Small->Leaflets.Num());
	TestTrue(TEXT("small level: under 256"), Small->Leaflets.Num() <= 255);
	return true;
}

/**
 * Run with -game (needs a renderer): captures through the D435Rig placed in the startup map (L_GreenhouseRow), checks
 * exposure, depth and stencil there, and writes Saved/CameraRigCheck/Level/{rgb,depth}.png. Skipped without the rig.
 */
namespace
{
	struct FViewStats
	{
		double Luma = 0.0, SaturatedFraction = 0.0, LeafFraction = 0.0, P10 = 0.0, Median = 0.0, P90 = 0.0;
	};

	FViewStats MeasureView(const FSimCapture& Frame)
	{
		FViewStats Stats;
		const int32 N = Frame.RgbK.Width * Frame.RgbK.Height;
		TArray<double> LeafLuma;
		int32 Saturated = 0;
		for (int32 I = 0; I < N; ++I)
		{
			const uint8 R = Frame.Rgb[3 * I], G = Frame.Rgb[3 * I + 1], B = Frame.Rgb[3 * I + 2];
			const double Y = 0.299 * R + 0.587 * G + 0.114 * B;
			Saturated += (R == 255 || G == 255 || B == 255);
			Stats.Luma += Y;
			if (Frame.Stencil.IsValidIndex(I) && Frame.Stencil[I] > 0)
			{
				LeafLuma.Add(Y);
			}
		}
		Stats.Luma /= FMath::Max(1, N);
		Stats.SaturatedFraction = double(Saturated) / FMath::Max(1, N);
		Stats.LeafFraction = double(LeafLuma.Num()) / FMath::Max(1, N);
		LeafLuma.Sort();
		auto Percentile = [&LeafLuma](double P) { return LeafLuma.Num() ? LeafLuma[FMath::Min(LeafLuma.Num() - 1, int32(P * LeafLuma.Num()))] : 0.0; };
		Stats.P10 = Percentile(0.1);
		Stats.Median = Percentile(0.5);
		Stats.P90 = Percentile(0.9);
		return Stats;
	}

	/** Stencil ids in the frame that are no registry leaf id (background plants must leave stencil 0). */
	int32 UnknownStencilIds(const FSimCapture& Frame, const TSet<int32>& Known)
	{
		TSet<int32> Unknown;
		for (uint16 Id : Frame.Stencil)
		{
			if (Id > 0 && !Known.Contains(Id))
			{
				Unknown.Add(Id);
			}
		}
		return Unknown.Num();
	}

	double MeanAbsDiff(const TArray<uint8>& A, const TArray<uint8>& B, double& OutMax)
	{
		OutMax = 0.0;
		if (A.Num() != B.Num() || A.IsEmpty())
		{
			OutMax = 255.0;
			return 255.0;
		}
		double Sum = 0.0;
		for (int32 I = 0; I < A.Num(); ++I)
		{
			const double D = FMath::Abs(int32(A[I]) - int32(B[I]));
			OutMax = FMath::Max(OutMax, D);
			Sum += D;
		}
		return Sum / A.Num();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimCameraLevelViewTest, "GreenhouseSim.Camera.LevelView", TestFlags)
bool FSimCameraLevelViewTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (-nullrhi)"));
		return true;
	}
	ASimCameraRig* Rig = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Game && Context.World())
		{
			for (TActorIterator<ASimCameraRig> It(Context.World()); It && !Rig; ++It)
			{
				Rig = *It;
			}
		}
	}
	if (!Rig)
	{
		AddInfo(TEXT("skipped: no SimCameraRig in a game world (run with -game on L_GreenhouseRow)"));
		return true;
	}
	FinishCompiling();
	Rig->DepthNoise.bEnabled = false;
	Rig->CaptureFrame(1);
	const FSimCapture Frame = Rig->CaptureFrame(2); // exposure and Lumen settle over frames
	if (!TestTrue(TEXT("capture is valid"), Frame.IsValid()))
	{
		return false;
	}
	const int32 N = Frame.RgbK.Width * Frame.RgbK.Height;
	int32 Saturated = 0, WithDepth = 0, LeafPixels = 0;
	double Luma = 0.0;
	TArray<double> LeafLuma;
	for (int32 I = 0; I < N; ++I)
	{
		const uint8 R = Frame.Rgb[3 * I], G = Frame.Rgb[3 * I + 1], B = Frame.Rgb[3 * I + 2];
		Saturated += (R == 255 || G == 255 || B == 255);
		Luma += 0.299 * R + 0.587 * G + 0.114 * B;
		WithDepth += Frame.DepthMm[I] > 0;
		if (Frame.Stencil.IsValidIndex(I) && Frame.Stencil[I] > 0)
		{
			++LeafPixels;
			LeafLuma.Add(0.299 * R + 0.587 * G + 0.114 * B);
		}
	}
	Luma /= N;
	TArray<FLesionGT> Gt;
	for (TActorIterator<ALesionManager> It(Rig->GetWorld()); It; ++It)
	{
		Gt = It->ComputeGroundTruth(Rig->RgbCapture, {Rig});
	}
	Note(*this, FString::Printf(TEXT("level view: mean luma %.0f, %.1f%% saturated, %.0f%% with depth, %.0f%% leaflet pixels, %d lesions in view, %.1f ms"),
		Luma, 100.0 * Saturated / N, 100.0 * WithDepth / N, 100.0 * LeafPixels / N, Gt.Num(), Frame.CaptureMs));
	LeafLuma.Sort();
	auto Percentile = [&LeafLuma](double P) { return LeafLuma.Num() ? LeafLuma[FMath::Min(LeafLuma.Num() - 1, int32(P * LeafLuma.Num()))] : 0.0; };
	Note(*this, FString::Printf(TEXT("leaflet luma: p10 %.0f, median %.0f, p90 %.0f"), Percentile(0.1), Percentile(0.5), Percentile(0.9)));
	TestTrue(TEXT("exposure: not dark"), Luma > 40.0);
	// Leaves transmit and scatter light; in a greenhouse even undersides are clearly lit, not black.
	// Unlit undersides (before the B3 lighting fix) gave p10 0 and median 15. Textured leaflets (B1b.7) are a darker,
	// truer green than the old flat colour: p10 about 33, median about 64.
	TestTrue(FString::Printf(TEXT("leaflet undersides lit (p10 luma %.0f > 25)"), Percentile(0.1)), Percentile(0.1) > 25.0);
	TestTrue(FString::Printf(TEXT("lit leaflets not blown out (p90 luma %.0f < 230)"), Percentile(0.9)), Percentile(0.9) < 230.0);
	TestTrue(TEXT("exposure: under 5% saturated"), Saturated < N / 20);
	TestTrue(TEXT("stencil captured"), Frame.Stencil.Num() == N);
	TestTrue(TEXT("plants in view"), LeafPixels > N / 50);
	TestTrue(TEXT("floor and plants have depth (the sky has none)"), WithDepth > N / 5);
	TestTrue(TEXT("project game mode"), Cast<AGreenhouseGameMode>(Rig->GetWorld()->GetAuthGameMode()) != nullptr);
	for (TActorIterator<APawn> It(Rig->GetWorld()); It; ++It)
	{
		TArray<UMeshComponent*> Meshes;
		It->GetComponents(Meshes);
		TestFalse(FString::Printf(TEXT("pawn %s shows no mesh in the frames"), *It->GetName()),
			Meshes.ContainsByPredicate([](const UMeshComponent* M) { return M->IsVisible() && !M->bHiddenInGame; }));
	}
	SaveImages(FPaths::ProjectSavedDir() / TEXT("CameraRigCheck/Level"), Frame);

	// Repeatability: the same view captured again differs only by sensor-like noise (the engine adds per-frame
	// noise and sub-pixel edge changes that are not worth chasing; ground truth and depth are deterministic).
	// The simulated RGB sensor noise is off here: it differs per frame on purpose. Engine noise grew with the
	// greenhouse (B1b.8: Lumen bounce off the white floor film): mean |diff| 1.6 before, about 2.9 after, about the
	// size of the simulated sensor noise. Stencil and depth must match exactly.
	const bool bRgbNoise = Rig->RgbNoise.bEnabled;
	Rig->RgbNoise.bEnabled = false;
	const FSimCapture Clean = Rig->CaptureFrame(3);
	const FSimCapture Again = Rig->CaptureFrame(4);
	double MaxDiff = 0.0;
	const double MeanDiff = MeanAbsDiff(Clean.Rgb, Again.Rgb, MaxDiff);
	double LeafDiff = 0.0;
	int32 LeafN = 0;
	for (int32 I = 0; I < Clean.Stencil.Num() && 3 * I + 2 < Again.Rgb.Num(); ++I)
	{
		if (Clean.Stencil[I] > 0)
		{
			for (int32 C = 0; C < 3; ++C)
			{
				LeafDiff += FMath::Abs(int32(Clean.Rgb[3 * I + C]) - int32(Again.Rgb[3 * I + C]));
			}
			LeafN += 3;
		}
	}
	LeafDiff /= FMath::Max(1, LeafN);
	Note(*this, FString::Printf(TEXT("repeat capture: mean |diff| %.3f (leaflets %.3f), max %.0f, stencil %s, depth %s"), MeanDiff, LeafDiff, MaxDiff,
		Clean.Stencil == Again.Stencil ? TEXT("same") : TEXT("differs"), Clean.DepthMm == Again.DepthMm ? TEXT("same") : TEXT("differs")));
	// Engine noise grows with brightness, so the limit is relative: 6 % of the mean luma (about 4.5 % measured).
	TestTrue(FString::Printf(TEXT("repeat capture differs by noise only (mean |diff| %.2f < 6%% of luma %.0f)"), MeanDiff, Luma), MeanDiff < 0.06 * Luma);
	TestTrue(TEXT("repeat capture: same stencil"), Clean.Stencil == Again.Stencil);
	TestTrue(TEXT("repeat capture: same depth"), Clean.DepthMm == Again.DepthMm);
	Rig->RgbNoise.bEnabled = bRgbNoise;

	// Seeded variation (B1b.8): every seed must still give a usable frame, and the same seed the same frame.
	AGreenhouseScene* Scene = nullptr;
	for (TActorIterator<AGreenhouseScene> It(Rig->GetWorld()); It && !Scene; ++It)
	{
		Scene = *It;
	}
	if (!TestNotNull(TEXT("GreenhouseScene in the level"), Scene))
	{
		return false;
	}
	TArray<FLeafRecord> Records;
	FString RegistryError;
	ULeafRegistryLibrary::BuildLeafRegistry(Rig->GetWorld(), Records, RegistryError);
	TSet<int32> Known;
	for (const FLeafRecord& Record : Records)
	{
		Known.Add(Record.LeafId);
	}
	TestEqual(TEXT("seed 0: every stencil id is a registry leaf id"), UnknownStencilIds(Frame, Known), 0);
	const int32 StartSeed = Scene->AppliedSeed;
	TArray<uint8> Seed3Rgb;
	TArray<uint16> Seed3Stencil, Seed3Depth;
	for (const int32 Seed : {1, 2, 3, 4, 5, 3})
	{
		Scene->ApplySeed(Seed);
		FinishCompiling();
		for (int32 Settle = 0; Settle < 3; ++Settle)
		{
			Rig->CaptureFrame(10 + Settle);
		}
		const FSimCapture Seeded = Rig->CaptureFrame(20); // same frame id: same sensor noise
		const FViewStats Stats = MeasureView(Seeded);
		Note(*this, FString::Printf(TEXT("seed %d: mean luma %.0f, %.1f%% saturated, %.0f%% leaflet pixels, leaflet luma p10 %.0f median %.0f p90 %.0f (%s)"),
			Seed, Stats.Luma, 100.0 * Stats.SaturatedFraction, 100.0 * Stats.LeafFraction, Stats.P10, Stats.Median, Stats.P90, *Scene->Describe().Left(80)));
		if (Seed == 3 && Seed3Rgb.IsEmpty())
		{
			Seed3Rgb = Seeded.Rgb;
			Seed3Stencil = Seeded.Stencil;
			Seed3Depth = Seeded.DepthMm;
		}
		else if (Seed == 3)
		{
			double SeedMax = 0.0;
			const double SeedDiff = MeanAbsDiff(Seed3Rgb, Seeded.Rgb, SeedMax);
			Note(*this, FString::Printf(TEXT("seed 3 again: mean |diff| %.3f, max %.0f"), SeedDiff, SeedMax));
			TestTrue(FString::Printf(TEXT("same seed, same frame (mean |diff| %.2f < 6%% of luma %.0f)"), SeedDiff, Stats.Luma), SeedDiff < 0.06 * Stats.Luma);
			TestTrue(TEXT("same seed, same stencil"), Seed3Stencil == Seeded.Stencil);
			TestTrue(TEXT("same seed, same depth"), Seed3Depth == Seeded.DepthMm);
			continue;
		}
		TestTrue(FString::Printf(TEXT("seed %d: not dark (mean luma %.0f > 40)"), Seed, Stats.Luma), Stats.Luma > 40.0);
		TestTrue(FString::Printf(TEXT("seed %d: undersides lit (p10 %.0f > 25)"), Seed, Stats.P10), Stats.P10 > 25.0);
		TestTrue(FString::Printf(TEXT("seed %d: not blown out (p90 %.0f < 230)"), Seed, Stats.P90), Stats.P90 < 230.0);
		TestTrue(FString::Printf(TEXT("seed %d: under 5%% saturated"), Seed), Stats.SaturatedFraction < 0.05);
		TestTrue(FString::Printf(TEXT("seed %d: plants in view"), Seed), Stats.LeafFraction > 0.02);
		TestEqual(FString::Printf(TEXT("seed %d: every stencil id is a registry leaf id"), Seed), UnknownStencilIds(Seeded, Known), 0);
		SaveImages(FPaths::ProjectSavedDir() / FString::Printf(TEXT("CameraRigCheck/Seed%d"), Seed), Seeded);
	}
	Scene->ApplySeed(StartSeed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimCameraReferenceViewTest, "GreenhouseSim.Camera.ReferenceView", TestFlags)
bool FSimCameraReferenceViewTest::RunTest(const FString& Parameters)
{
	// The viewpoint of greenhouse-edge/data/reference/row_01.png (B1b.9): level, about 1.8 m from the gutter and 50 cm
	// up, facing plant 2. Scale from the photo itself: the gutter wall is about 1.6 fruit diameters tall (about 11 cm);
	// its top and bottom edges then fix distance and height (a phone's main camera is close to the D435's 69 degrees). Saves Saved/CameraRigCheck/Reference for tools/make_side_by_side.py; the rig goes back after.
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (-nullrhi)"));
		return true;
	}
	ASimCameraRig* Rig = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Game && Context.World())
		{
			for (TActorIterator<ASimCameraRig> It(Context.World()); It && !Rig; ++It)
			{
				Rig = *It;
			}
		}
	}
	if (!Rig)
	{
		AddInfo(TEXT("skipped: no SimCameraRig in a game world (run with -game on L_GreenhouseRow)"));
		return true;
	}
	FinishCompiling();
	const FTransform Pose = Rig->GetActorTransform();
	Rig->SetActorLocation(FVector(0.0, -195.0, 50.0));
	for (int32 Settle = 0; Settle < 3; ++Settle)
	{
		Rig->CaptureFrame(30 + Settle);
	}
	const FSimCapture Frame = Rig->CaptureFrame(40);
	if (!TestTrue(TEXT("capture is valid"), Frame.IsValid()))
	{
		Rig->SetActorTransform(Pose);
		return false;
	}
	const FViewStats Stats = MeasureView(Frame);
	Note(*this, FString::Printf(TEXT("reference view: mean luma %.0f, %.0f%% leaflet pixels, leaflet luma p10 %.0f median %.0f p90 %.0f"),
		Stats.Luma, 100.0 * Stats.LeafFraction, Stats.P10, Stats.Median, Stats.P90));
	SaveImages(FPaths::ProjectSavedDir() / TEXT("CameraRigCheck/Reference"), Frame);

	// Close-up of plant 2's second fruit truss (about 64 cm up), for leaflet and fruit detail.
	Rig->SetActorLocation(FVector(0.0, -45.0, 64.0));
	for (int32 Settle = 0; Settle < 3; ++Settle)
	{
		Rig->CaptureFrame(50 + Settle);
	}
	const FSimCapture Closeup = Rig->CaptureFrame(60);
	Rig->SetActorTransform(Pose);
	TestTrue(TEXT("close-up capture is valid"), Closeup.IsValid());
	SaveImages(FPaths::ProjectSavedDir() / TEXT("CameraRigCheck/Closeup"), Closeup);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimCameraRobotScanViewTest, "GreenhouseSim.Camera.RobotScanView", TestFlags)
bool FSimCameraRobotScanViewTest::RunTest(const FString& Parameters)
{
	// The wrist camera at each stop of the robot's scan route (B6.4), and the robot seen from the aisle. Saves
	// Saved/CameraRigCheck/RobotStop<N> and RobotOverview; the rig and the robot go back after.
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (-nullrhi)"));
		return true;
	}
	ASimCameraRig* Rig = nullptr;
	ASprayRobot* Robot = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::Game && Context.World())
		{
			for (TActorIterator<ASimCameraRig> It(Context.World()); It && !Rig; ++It) { Rig = *It; }
			for (TActorIterator<ASprayRobot> It(Context.World()); It && !Robot; ++It) { Robot = *It; }
		}
	}
	if (!Rig || !Robot)
	{
		AddInfo(TEXT("skipped: no SimCameraRig and SprayRobot in a game world (run with -game on L_GreenhouseRow)"));
		return true;
	}
	TestTrue(TEXT("the robot is parked, not scanning (the link has no edge)"), !Robot->IsScanning());
	FinishCompiling();
	const FTransform Pose = Rig->GetActorTransform();
	const URobotConfig* Config = Robot->Config ? Robot->Config.Get() : GetDefault<URobotConfig>();
	TestTrue(TEXT("robot has its UR5e meshes"), Config->LinkMeshes.Num() == ASprayRobot::NumLinks);
	Robot->StartScan(Rig);
	int32 FrameId = 100;
	for (int32 Stop = 0; Stop < Config->ScanPoses.Num(); ++Stop)
	{
		Robot->PrepareFrame(); // first frame at this stop
		TestEqual(TEXT("scan stop"), Robot->GetScanIndex(), Stop);
		for (int32 Settle = 0; Settle < 3; ++Settle)
		{
			Rig->CaptureFrame(FrameId++);
		}
		const FSimCapture Frame = Rig->CaptureFrame(FrameId++);
		if (!TestTrue(TEXT("capture is valid"), Frame.IsValid()))
		{
			break;
		}
		const FViewStats Stats = MeasureView(Frame);
		Note(*this, FString::Printf(TEXT("stop %d: camera %s, mean luma %.0f, %.0f%% leaflet pixels, leaflet luma median %.0f"),
			Stop, *Rig->GetActorLocation().ToString(), Stats.Luma, 100.0 * Stats.LeafFraction, Stats.Median));
		TestTrue(TEXT("camera rig follows the wrist"), Rig->GetActorTransform().Equals(Robot->GetCameraTransform(), 1e-3));
		TestTrue(FString::Printf(TEXT("stop %d sees the plant (%.0f%% leaflet pixels)"), Stop, 100.0 * Stats.LeafFraction), Stats.LeafFraction > 0.2);
		SaveImages(FPaths::ProjectSavedDir() / FString::Printf(TEXT("CameraRigCheck/RobotStop%d"), Stop), Frame);
		// The scan plant's (plant 2) best-seen leaflets, for picking lesion_schedule.json lesions the route sees.
		TMap<int32, int32> Pixels;
		for (const uint16 Id : Frame.Stencil)
		{
			if (Id > 2 * 400 && Id <= 3 * 400)
			{
				++Pixels.FindOrAdd(Id);
			}
		}
		Pixels.ValueSort([](int32 A, int32 B) { return A > B; });
		FString Best;
		int32 Shown = 0;
		for (const TPair<int32, int32>& Leaf : Pixels)
		{
			if (Shown++ == 6) { break; }
			Best += FString::Printf(TEXT(" %d:%d"), Leaf.Key, Leaf.Value);
		}
		Note(*this, FString::Printf(TEXT("stop %d: plant 2 leaflets (id:pixels)%s"), Stop, *Best));
		for (int32 K = 1; K < Config->ScanPoses[Stop].Frames; ++K)
		{
			Robot->PrepareFrame();
		}
	}

	// The robot at the second stop, seen from down the aisle.
	Robot->PrepareFrame();
	Robot->PrepareFrame(); // next round: stop 0 again, then hold
	Rig->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	const FVector Eye(-130.0, -190.0, 140.0);
	Rig->SetActorLocationAndRotation(Eye, FRotationMatrix::MakeFromX(Robot->GetCameraTransform().GetLocation() - FVector(0.0, 0.0, 25.0) - Eye).Rotator());
	for (int32 Settle = 0; Settle < 3; ++Settle)
	{
		Rig->CaptureFrame(FrameId++);
	}
	const FSimCapture Overview = Rig->CaptureFrame(FrameId++);
	TestTrue(TEXT("overview capture is valid"), Overview.IsValid());
	SaveImages(FPaths::ProjectSavedDir() / TEXT("CameraRigCheck/RobotOverview"), Overview);

	Robot->StopScan();
	Rig->SetActorTransform(Pose);
	TestFalse(TEXT("robot parked again"), Robot->IsScanning());
	return true;
}

#endif
