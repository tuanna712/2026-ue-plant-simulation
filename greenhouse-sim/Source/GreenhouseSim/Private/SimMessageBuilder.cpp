#include "SimMessageBuilder.h"

#include "SimCameraRig.h"

FWirePose FSimMessageBuilder::ToWirePose(const FTransform& RosPose)
{
	FWirePose Out;
	Out.Position = RosPose.GetTranslation();
	Out.Orientation = RosPose.GetRotation().GetNormalized();
	return Out;
}

FWireIntrinsics FSimMessageBuilder::ToWireIntrinsics(const FSimIntrinsics& K)
{
	FWireIntrinsics Out;
	Out.Width = K.Width;
	Out.Height = K.Height;
	Out.Fx = K.Fx;
	Out.Fy = K.Fy;
	Out.Cx = K.Cx;
	Out.Cy = K.Cy;
	return Out;
}

FFrameMsg FSimMessageBuilder::MakeFrame(const FSimCapture& Capture, int32 SimDay, double SimTimeS)
{
	FFrameMsg Out;
	Out.FrameId = Capture.FrameId;
	Out.SimDay = SimDay;
	Out.SimTimeS = SimTimeS;
	Out.Rgb = Capture.Rgb;
	Out.Depth = Capture.DepthMm;
	Out.RgbIntrinsics = ToWireIntrinsics(Capture.RgbK);
	Out.DepthIntrinsics = ToWireIntrinsics(Capture.DepthK);
	Out.RgbPose = ToWirePose(Capture.OpticalPose);
	Out.DepthPose = Out.RgbPose;
	return Out;
}

FGroundTruthMsg FSimMessageBuilder::MakeGroundTruth(const FSimCapture& Capture, TArray<FLesionGT> Lesions)
{
	FGroundTruthMsg Out;
	Out.FrameId = Capture.FrameId;
	Out.Lesions = MoveTemp(Lesions);
	Out.bHasStencil = Capture.Stencil.Num() > 0 && Capture.Stencil.Num() == Capture.RgbK.Width * Capture.RgbK.Height;
	if (Out.bHasStencil)
	{
		Out.StencilHeight = Capture.RgbK.Height;
		Out.StencilWidth = Capture.RgbK.Width;
		Out.Stencil = Capture.Stencil;
	}
	return Out;
}
