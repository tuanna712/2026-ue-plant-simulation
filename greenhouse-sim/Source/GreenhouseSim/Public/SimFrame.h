#pragma once

#include "CoreMinimal.h"

/**
 * Pinhole camera without distortion, as sent in FrameMsg (protocol/geometry.py Intrinsics).
 * Pixel coordinates have their origin at the top-left pixel corner, so the centre of pixel (i, j) is (i + 0.5, j + 0.5).
 */
struct GREENHOUSESIM_API FSimIntrinsics
{
	int32 Width = 0;
	int32 Height = 0;
	double Fx = 0.0;
	double Fy = 0.0;
	double Cx = 0.0;
	double Cy = 0.0;

	/** Square pixels, principal point at the image centre: what a USceneCaptureComponent2D renders. */
	static FSimIntrinsics FromHorizontalFov(int32 Width, int32 Height, double HorizontalFovDeg);

	double VerticalFovDeg() const;

	/** Point in the optical frame (meters; z forward, x right, y down) seen at pixel (U, V) with z-depth DepthM. */
	FVector BackProject(double U, double V, double DepthM) const;
};

/**
 * Conversions from Unreal (left-handed, cm; X forward, Y right, Z up) to ROS REP 103 (right-handed, m;
 * x forward, y left, z up). A returned FTransform holds ROS values: translation in meters, rotation as a
 * right-handed quaternion (x, y, z, w) whose axes are the frame's axes expressed in the ROS world.
 */
namespace SimFrame
{
	/** Unreal world point (cm) -> ROS world point (m). */
	GREENHOUSESIM_API FVector UnrealToRosPosition(const FVector& UnrealCm);

	/** Unreal direction -> ROS direction (no scaling). */
	GREENHOUSESIM_API FVector UnrealToRosDirection(const FVector& UnrealDirection);

	/** Pose of an Unreal body (X forward, Y right, Z up) -> pose of the same body as a ROS body frame (x forward, y left, z up). */
	GREENHOUSESIM_API FTransform UnrealToRos(const FTransform& UnrealPose);

	/** Pose of an Unreal camera (looking along X) -> pose of its ROS optical frame (z forward, x right, y down). */
	GREENHOUSESIM_API FTransform UnrealCameraToRosOptical(const FTransform& UnrealCameraPose);

	/** ROS world point (m) -> Unreal world point (cm). */
	GREENHOUSESIM_API FVector RosToUnrealPosition(const FVector& RosM);

	/** Inverse of UnrealToRos: a ROS body pose -> the Unreal pose of the same body. */
	GREENHOUSESIM_API FTransform RosToUnreal(const FTransform& RosPose);

	/** Inverse of UnrealCameraToRosOptical: a ROS optical frame -> an Unreal camera pose looking along its X. */
	GREENHOUSESIM_API FTransform RosOpticalToUnrealCamera(const FTransform& RosOptical);
}
