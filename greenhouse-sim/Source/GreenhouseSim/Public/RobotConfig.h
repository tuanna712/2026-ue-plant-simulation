#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "UrArm.h"
#include "RobotConfig.generated.h"

class UMaterialInterface;
class UStaticMesh;

/** One stop of the scan route: where the cart, the lift and the wrist camera go, and for how many frames. */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FRobotScanPose
{
	GENERATED_BODY()

	/** Cart position along the rail (actor X), cm from the actor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scan")
	double CartXCm = 0.0;

	/** Lift height above its lowest position, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scan", meta = (ClampMin = "0"))
	double LiftCm = 0.0;

	/** Camera position relative to the robot base in actor axes (X along the rail, Y towards the row, Z up), cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scan")
	FVector CameraCm = FVector(15.0, 30.0, 30.0);

	/** Camera pitch, degrees (negative looks down); the camera always faces the row (actor +Y). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scan", meta = (ClampMin = "-60", ClampMax = "60"))
	double PitchDeg = 0.0;

	/** Frames captured at this stop before the next one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Scan", meta = (ClampMin = "1"))
	int32 Frames = 30;
};

/**
 * The spraying robot (asset Core/DA_RobotConfig): a UR arm on a lift on a pipe-rail cart, with the D435 and the nozzle on
 * its flange. Another arm of the UR family is a new mesh set and DH parameters here, no code change (FUrArm). Defaults
 * are the UR5e; link meshes come from tools/make_robot_meshes.py via make_robot_assets.py.
 */
UCLASS(BlueprintType)
class GREENHOUSESIM_API URobotConfig : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	URobotConfig();

	/** Base, shoulder, upper arm, forearm, wrist 1, 2, 3, each in its DH frame (SM_UR5e_*). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arm")
	TArray<TObjectPtr<UStaticMesh>> LinkMeshes;

	/** DH parameters, meters and degrees (standard convention, FUrArm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arm")
	TArray<double> DhD;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arm")
	TArray<double> DhA;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arm")
	TArray<double> DhAlphaDeg;

	/** Joint limits in degrees. The shoulder keeps the upper arm above the base and the elbow on one side. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arm")
	TArray<double> JointMinDeg;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arm")
	TArray<double> JointMaxDeg;

	/** Joints while parked (not scanning), degrees: folded, below the camera's height. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arm")
	TArray<double> ParkJointsDeg;

	/** Nozzle on the flange, in the flange's Unreal frame (Z out of the flange); the nozzle sprays along its X. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tool")
	FTransform NozzleOffset;

	/** Camera on the flange, same frame; the camera looks along its X. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tool")
	FTransform CameraOffset;

	/** Robot base height above the floor with the lift at its lowest, cm (cart on the pipe rail plus the lift column). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cart", meta = (ClampMin = "0"))
	double CartHeightCm = 30.0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cart", meta = (ClampMin = "0"))
	double LiftMaxCm = 150.0;

	/** Cart position along the rail while parked, cm from the actor (out of the id plants' views). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Cart")
	double ParkCartXCm = -300.0;

	/** Half the spray cone's opening angle (only drawn; hits use SprayRadiusMm). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spray", meta = (ClampMin = "1", ClampMax = "60"))
	double SprayConeHalfAngleDeg = 12.0;

	/** How far the spray reaches from the nozzle, cm. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spray", meta = (ClampMin = "1"))
	double SprayRangeCm = 40.0;

	/** Footprint radius on the leaf (r_spray); keep in step with r_spray_mm in greenhouse-edge/config/disease_settings.yaml. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spray", meta = (ClampMin = "1"))
	double SprayRadiusMm = 25.0;

	/** Drawn spray (hidden from the robot camera). Empty mesh = the engine cone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spray")
	TObjectPtr<UStaticMesh> SprayMesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Spray")
	TObjectPtr<UMaterialInterface> SprayMaterial;

	/** Scan route for one plant, repeated: bottom to top of the canopy. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Scan")
	TArray<FRobotScanPose> ScanPoses;

	/** The arm built from DhD, DhA and DhAlphaDeg (UR5e if they are not six values each). */
	FUrArm Arm() const;

	/** Joint limits in radians; false (and wide limits) if the arrays are not six values each. */
	bool JointLimits(double OutMin[6], double OutMax[6]) const;
};
