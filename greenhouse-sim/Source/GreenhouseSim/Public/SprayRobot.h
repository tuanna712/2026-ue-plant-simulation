#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ProtocolMessages.h"
#include "SprayRobot.generated.h"

class ALesionManager;
class ASimCameraRig;
class URobotConfig;
class USceneComponent;
class UStaticMeshComponent;

/**
 * The spraying robot: a cart on the aisle's pipe rail (actor X), a lift, and a UR arm (URobotConfig) with the D435 rig
 * and a nozzle on its flange. Joint angles come from closed-form inverse kinematics (FUrArm), so every move is exact
 * and repeatable; there is no motion over time (commands run between frames, see the protocol's frame order).
 *
 * Idle, the cart is parked and the camera rig keeps its level pose. StartScan takes the rig onto the flange and follows
 * the config's scan route, one stop per FRobotScanPose.Frames frames (PrepareFrame, before each capture).
 * ExecuteCommand moves the nozzle to a command's target and sprays: the lesions whose centre lies within the spray
 * radius of the point the spray hits (first surface along the nozzle's axis) are reported as hit.
 */
UCLASS()
class GREENHOUSESIM_API ASprayRobot : public AActor
{
	GENERATED_BODY()

public:
	static constexpr int32 NumLinks = 7;

	ASprayRobot();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot")
	TObjectPtr<URobotConfig> Config;

	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TObjectPtr<USceneComponent> Rail;

	/** Moves along the rail (relative X). */
	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TObjectPtr<USceneComponent> Cart;

	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TObjectPtr<UStaticMeshComponent> CartBody;

	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TObjectPtr<UStaticMeshComponent> LiftColumn;

	/** The arm's base frame (on top of the lift). */
	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TObjectPtr<USceneComponent> Base;

	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TArray<TObjectPtr<UStaticMeshComponent>> Links;

	/** Sprays along its X. */
	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TObjectPtr<USceneComponent> Nozzle;

	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TObjectPtr<UStaticMeshComponent> NozzleBody;

	/** The camera rig attaches here while scanning (looks along X). */
	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TObjectPtr<USceneComponent> CameraMount;

	/** Drawn for a spray's duration where it happened; hidden from scene captures. */
	UPROPERTY(VisibleAnywhere, Category = "Robot")
	TObjectPtr<UStaticMeshComponent> SprayCone;

	/** Joint angles in radians. */
	void SetJoints(const double Q[6]);
	void GetJoints(double OutQ[6]) const;

	/** Cart position along the rail and lift height, cm (clamped to the lift's range). */
	void SetCart(double CartXCm, double LiftCm);
	double GetCartX() const { return CartX; }
	double GetLift() const { return Lift; }

	/** Back to the parked pose (config ParkCartXCm, lift down, ParkJointsDeg). */
	void Park();

	/** World transforms, updated by SetJoints and SetCart. */
	FTransform GetFlangeTransform() const;
	FTransform GetNozzleTransform() const;
	FTransform GetCameraTransform() const;

	/**
	 * Puts the camera (looking along its X) at a world pose with the current cart and lift, if the arm can reach it within
	 * its joint limits; otherwise nothing moves and OutDetail says why.
	 */
	bool MoveCameraTo(const FTransform& CameraWorld, FString& OutDetail);

	/**
	 * Points the nozzle along NozzleWorld's X from its location. The roll about the spray axis is free, and the lift may
	 * move; the cart stays. False (nothing moves) if no roll and lift reach it.
	 */
	bool MoveNozzleTo(const FTransform& NozzleWorld, FString& OutDetail);

	/**
	 * Runs one protocol command: moves the nozzle to nozzle_target (ROS optical-style pose: the nozzle sprays along z),
	 * then sprays if asked. Arm targets are not supported (ok = false). Hits as described above; Lesions may be null
	 * (no hits).
	 */
	FCommandResultMsg ExecuteCommand(const FCommandMsg& Command, const ALesionManager* Lesions, double FrameRate);

	/** The world point the spray from the current nozzle pose lands on; false if nothing within reach. */
	bool SprayHitPoint(FVector& OutHit) const;

	/** Takes the camera rig onto the flange and starts the scan route at its first stop. */
	void StartScan(ASimCameraRig* Rig);
	/** Lets go of the camera rig (it keeps its world pose) and parks. */
	void StopScan();
	bool IsScanning() const { return bScanning; }
	ASimCameraRig* GetCameraRig() const { return CameraRig.Get(); }

	/** Before each capture: moves to the current scan stop (also back from a spray pose), counts the frame, fades the spray. */
	void PrepareFrame();

	/** Index of the scan stop the next frame is captured at. */
	int32 GetScanIndex() const { return ScanIndex; }

	/** The camera pose a scan stop asks for, in the world. */
	FTransform ScanCameraTransform(int32 Index) const;

	int32 NumSprays() const { return Sprays; }
	int32 NumUnreachable() const { return Unreachable; }

protected:
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;

private:
	void ApplyConfig();
	FTransform BaseTransformFor(double CartXCm, double LiftCm) const;
	bool AboveFloor(const double Q[6], const FTransform& BaseWorld) const;
	void ShowSpray(const FTransform& NozzleWorld, double DurationS, double FrameRate);

	double Joints[6] = {};
	double CartX = 0.0;
	double Lift = 0.0;
	bool bScanning = false;
	int32 ScanIndex = 0;
	int32 FramesAtStop = 0;
	int32 SprayFramesLeft = 0;
	int32 Sprays = 0;
	int32 Unreachable = 0;
	/** Joints of the last scan stop reached: a scan move starts from them, so a spray in between does not change the
	 * solution the arm comes back to. */
	double ScanJoints[6] = {};
	bool bHasScanJoints = false;
	TWeakObjectPtr<ASimCameraRig> CameraRig;
};
