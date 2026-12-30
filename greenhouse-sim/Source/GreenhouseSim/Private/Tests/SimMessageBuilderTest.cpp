#include "SimTestWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Components/SceneCaptureComponent2D.h"
#include "EngineUtils.h"
#include "Misc/App.h"

#include "LesionManager.h"
#include "PlantIdentityComponent.h"
#include "ProtocolCodec.h"
#include "SimBridgeLink.h"
#include "SimCameraRig.h"
#include "SimLockstepSubsystem.h"
#include "SimMessageBuilder.h"

using namespace GreenhouseSimTests;

namespace
{
	/** Round trip through the wire format; the decoder applies every check the Python decoder does. */
	template <typename T>
	bool Decodes(FAutomationTestBase& Test, const T& Msg, FProtocolMessage& Out)
	{
		FString Error;
		const bool bOk = FProtocolCodec::Decode(FProtocolCodec::Encode(Msg), Out, Error);
		Test.TestTrue(FString::Printf(TEXT("%s decodes (%s)"), FProtocolCodec::TypeName(FProtocolMessage(TInPlaceType<T>(), Msg)), *Error), bOk);
		return bOk;
	}

	USimLockstepSubsystem* LevelSubsystem(ASimCameraRig*& OutRig, ALesionManager*& OutLesions)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::Game || !World) { continue; }
			TActorIterator<ASimCameraRig> Rig(World);
			TActorIterator<ALesionManager> Lesions(World);
			if (Rig && Lesions)
			{
				OutRig = *Rig;
				OutLesions = *Lesions;
				return World->GetSubsystem<USimLockstepSubsystem>();
			}
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimMessageBuilderTest, "GreenhouseSim.Bridge.MessageBuilder", TestFlags)
bool FSimMessageBuilderTest::RunTest(const FString& Parameters)
{
	FSimCapture Capture;
	Capture.FrameId = 12;
	Capture.RgbK = FSimIntrinsics::FromHorizontalFov(4, 2, 69.0);
	Capture.DepthK = Capture.RgbK;
	Capture.Rgb.Init(7, 4 * 2 * 3);
	Capture.DepthMm = {0, 400, 401, 402, 500, 501, 502, 65535};
	Capture.Stencil = {0, 1, 2, 3, 0, 0, 255, 21};
	// Optical frame looking along ROS +x (z forward): rotation from the optical axes into the world.
	const FQuat Optical = FQuat(FMatrix(FVector(0, -1, 0), FVector(0, 0, -1), FVector(1, 0, 0), FVector::ZeroVector));
	Capture.OpticalPose = FTransform(Optical, FVector(1.5, -0.25, 0.45));

	const FFrameMsg Frame = FSimMessageBuilder::MakeFrame(Capture, 3, 1.25);
	TestEqual(TEXT("frame id"), Frame.FrameId, int64(12));
	TestEqual(TEXT("sim day"), Frame.SimDay, 3);
	TestEqual(TEXT("sim time"), Frame.SimTimeS, 1.25);
	TestEqual(TEXT("position in meters"), Frame.RgbPose.Position, FVector(1.5, -0.25, 0.45));
	TestTrue(TEXT("unit quaternion"), FMath::IsNearlyEqual(Frame.RgbPose.Orientation.Size(), 1.0, 1e-9));
	TestTrue(TEXT("optical z maps to world +x"), Frame.RgbPose.Orientation.RotateVector(FVector(0, 0, 1)).Equals(FVector(1, 0, 0), 1e-9));
	TestTrue(TEXT("depth pose is the rgb pose"), Frame.DepthPose.Position == Frame.RgbPose.Position && Frame.DepthPose.Orientation == Frame.RgbPose.Orientation);
	TestEqual(TEXT("fx"), Frame.RgbIntrinsics.Fx, Capture.RgbK.Fx);
	TestEqual(TEXT("depth copied"), Frame.Depth, Capture.DepthMm);

	FLesionGT Lesion;
	Lesion.LesionId = 5;
	Lesion.PlantId = 1;
	Lesion.LeafId = 21;
	Lesion.Box = FVector4(0, 0, 2, 1);
	Lesion.SizePx = 2;
	const FGroundTruthMsg Gt = FSimMessageBuilder::MakeGroundTruth(Capture, {Lesion});
	TestTrue(TEXT("stencil kept"), Gt.bHasStencil && Gt.StencilHeight == 2 && Gt.StencilWidth == 4 && Gt.Stencil == Capture.Stencil);
	TestEqual(TEXT("lesions kept"), Gt.Lesions.Num(), 1);

	FProtocolMessage Out;
	if (Decodes(*this, Frame, Out))
	{
		TestEqual(TEXT("decoded rgb"), Out.Get<FFrameMsg>().Rgb, Capture.Rgb);
	}
	if (Decodes(*this, Gt, Out))
	{
		TestEqual(TEXT("decoded stencil"), Out.Get<FGroundTruthMsg>().Stencil, Capture.Stencil);
	}

	Capture.Stencil.Reset(); // the rig leaves it empty when the stencil capture was not valid
	const FGroundTruthMsg NoStencil = FSimMessageBuilder::MakeGroundTruth(Capture, {});
	TestFalse(TEXT("no stencil"), NoStencil.bHasStencil);
	Decodes(*this, NoStencil, Out);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLockstepLevelTest, "GreenhouseSim.Bridge.LevelLink", TestFlags)
bool FSimLockstepLevelTest::RunTest(const FString& Parameters)
{
	ASimCameraRig* Rig = nullptr;
	ALesionManager* Lesions = nullptr;
	USimLockstepSubsystem* Subsystem = LevelSubsystem(Rig, Lesions);
	if (!Subsystem)
	{
		AddInfo(TEXT("skipped: no greenhouse level in a game world (run with -game on L_GreenhouseRow)"));
		return true;
	}
	if (FParse::Param(FCommandLine::Get(), TEXT("NoSimBridge")))
	{
		TestNull(TEXT("-NoSimBridge: no link"), Subsystem->GetLink());
		return true;
	}
	if (!TestNotNull(TEXT("the level binds the link"), Subsystem->GetLink())) { return false; }
	Note(*this, FString::Printf(TEXT("bound %s and %s"), *Subsystem->GetLink()->SimToEdgeEndpoint(), *Subsystem->GetLink()->EdgeToSimEndpoint()));
	TestTrue(TEXT("sim->edge on the configured port 5555"), Subsystem->GetLink()->SimToEdgeEndpoint().EndsWith(TEXT(":5555")));
	TestTrue(TEXT("edge->sim on the configured port 5556"), Subsystem->GetLink()->EdgeToSimEndpoint().EndsWith(TEXT(":5556")));
	TestNotNull(TEXT("lockstep created"), Subsystem->GetLockstep());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimLevelFrameTest, "GreenhouseSim.Bridge.LevelFrame", TestFlags)
bool FSimLevelFrameTest::RunTest(const FString& Parameters)
{
	if (!FApp::CanEverRender())
	{
		AddInfo(TEXT("skipped: no renderer (-nullrhi)"));
		return true;
	}
	ASimCameraRig* Rig = nullptr;
	ALesionManager* Lesions = nullptr;
	if (!LevelSubsystem(Rig, Lesions))
	{
		AddInfo(TEXT("skipped: no greenhouse level in a game world (run with -game on L_GreenhouseRow)"));
		return true;
	}
	FinishCompiling(); // a freshly rebuilt level may still be compiling the stencil view's shaders
	const FSimCapture Capture = Rig->CaptureFrame(7);
	if (!TestTrue(TEXT("capture is valid"), Capture.IsValid())) { return false; }
	if (!TestEqual(TEXT("capture has a stencil image"), Capture.Stencil.Num(), Capture.RgbK.Width * Capture.RgbK.Height)) { return false; }
	const TArray<FLesionGT> Gt = Lesions->ComputeGroundTruth(Rig->RgbCapture, {Rig});
	const FFrameMsg Frame = FSimMessageBuilder::MakeFrame(Capture, Lesions->GetDayState().SimDay, 0.0);
	const FGroundTruthMsg GtMsg = FSimMessageBuilder::MakeGroundTruth(Capture, Gt);
	TestEqual(TEXT("848 x 480"), Frame.RgbIntrinsics.Width * 1000 + Frame.RgbIntrinsics.Height, 848480);
	TestTrue(TEXT("stencil present"), GtMsg.bHasStencil);
	FProtocolMessage Out;
	Decodes(*this, Frame, Out);
	Decodes(*this, GtMsg, Out);
	const int64 Bytes = FProtocolCodec::Encode(Frame)[2].Num() + FProtocolCodec::Encode(Frame)[3].Num();
	Note(*this, FString::Printf(TEXT("frame %d: %d visible lesions, %.2f MB of blobs, capture %.1f ms"), Capture.FrameId, Gt.Num(), Bytes / 1e6, Capture.CaptureMs));

	// Ground truth decides occlusion with line traces: they must hit what the depth image shows.
	{
		const FTransform Pose = Rig->RgbCapture->GetComponentTransform();
		const FSimIntrinsics& K = Capture.RgbK;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(TraceVsDepth), false);
		Q.AddIgnoredActor(Rig);
		int32 N = 0, Closer = 0, Farther = 0, Miss = 0;
		for (int32 V = 4; V < K.Height; V += 12)
		{
			for (int32 U = 4; U < K.Width; U += 12)
			{
				const int32 I = V * K.Width + U;
				if (!Capture.Stencil[I] || !Capture.DepthMm[I]) { continue; }
				const FVector Dir = Pose.TransformVectorNoScale(FVector(1.0, (U + 0.5 - K.Cx) / K.Fx, -(V + 0.5 - K.Cy) / K.Fy));
				const double Expected = Capture.DepthMm[I] / 10.0 * Dir.Size();
				FHitResult Hit;
				++N;
				if (!Rig->GetWorld()->LineTraceSingleByChannel(Hit, Pose.GetLocation(), Pose.GetLocation() + Dir.GetSafeNormal() * (Expected + 5.0), ECC_Visibility, Q)) { ++Miss; continue; }
				if (Hit.Distance < Expected - 1.0) { ++Closer; }
				else if (Hit.Distance > Expected + 1.0) { ++Farther; }
			}
		}
		Note(*this, FString::Printf(TEXT("traces vs depth on %d leaf pixels: %d hit closer, %d farther, %d miss (1 cm tolerance)"), N, Closer, Farther, Miss));
		TestTrue(TEXT("enough leaf pixels sampled"), N >= 40);
		TestTrue(TEXT("traces agree with the depth image on 95% of leaf pixels"), (Closer + Farther + Miss) * 20 <= N);
	}

	// One active lesion in the middle of every leaflet the stencil shows: most must come out in the ground truth,
	// on their own leaf, inside the image.
	TMap<int32, int32> LeafPixels;
	for (uint16 Id : Capture.Stencil)
	{
		if (Id) { ++LeafPixels.FindOrAdd(Id); }
	}
	const FDayStateMsg Saved = Lesions->GetDayState();
	FDayStateMsg Probe;
	Probe.SimDay = 99;
	for (const TPair<int32, int32>& Leaf : LeafPixels)
	{
		if (Leaf.Value < 400) { continue; } // only leaflets with a fair share of pixels
		FLesionState& L = Probe.Lesions.AddDefaulted_GetRef();
		L.LesionId = 1000 + Leaf.Key;
		L.PlantId = (Leaf.Key - 1) / UPlantIdentityComponent::MaxLeafletsPerPlant;
		L.LeafId = Leaf.Key;
		L.Uv = FVector2D(0.5, 0.5); // inside every outline (midrib, half way)
		L.RadiusMm = 6.0;
		L.Stage = ELesionStage::Active;
	}
	Lesions->ApplyDayState(Probe);
	const TArray<FLesionGT> ProbeGt = Lesions->ComputeGroundTruth(Rig->RgbCapture, {Rig});
	Lesions->ApplyDayState(Saved);
	int32 OnOwnLeaf = 0;
	for (const FLesionGT& G : ProbeGt)
	{
		const int32 Cx = FMath::Clamp(int32((G.Box.X + G.Box.Z) / 2), 0, Capture.RgbK.Width - 1);
		const int32 Cy = FMath::Clamp(int32((G.Box.Y + G.Box.W) / 2), 0, Capture.RgbK.Height - 1);
		OnOwnLeaf += Capture.Stencil[Cy * Capture.RgbK.Width + Cx] == G.LeafId;
		TestTrue(TEXT("box inside the image"), G.Box.X >= 0 && G.Box.Y >= 0 && G.Box.Z <= Capture.RgbK.Width && G.Box.W <= Capture.RgbK.Height);
	}
	TArray<int32> Visible;
	LeafPixels.GetKeys(Visible);
	Visible.Sort();
	Note(*this, FString::Printf(TEXT("probe: %d lesions on %d visible leaflets, %d in ground truth, %d centered on their own leaf; leaf ids in view: %s"),
		Probe.Lesions.Num(), LeafPixels.Num(), ProbeGt.Num(), OnOwnLeaf, *FString::JoinBy(Visible, TEXT(" "), [](int32 Id) { return FString::FromInt(Id); })));
	Note(*this, FString::Printf(TEXT("probe ground truth (leaf:size px): %s"), *FString::JoinBy(ProbeGt, TEXT(" "),
		[](const FLesionGT& G) { return FString::Printf(TEXT("%d:%d"), G.LeafId, G.SizePx); })));
	TestTrue(TEXT("probe lesions placed"), Probe.Lesions.Num() >= 5);
	TestTrue(TEXT("most probe lesions are in the ground truth"), ProbeGt.Num() * 10 >= Probe.Lesions.Num() * 7);
	TestTrue(TEXT("most ground-truth boxes sit on their own leaf"), OnOwnLeaf * 10 >= ProbeGt.Num() * 7);
	return true;
}

#endif
