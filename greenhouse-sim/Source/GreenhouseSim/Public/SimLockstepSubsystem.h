#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "SimBridgeLink.h"
#include "SimLockstep.h"
#include "SimLockstepSubsystem.generated.h"

class ALesionManager;
class ASimCameraRig;
class ASprayRobot;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnSimDetections, const FDetectionsMsg&);

/**
 * Runs the sim in lockstep with the edge app while a level with an ASimCameraRig and an ALesionManager plays
 * (settings: USimBridgeSettings). Binds the link on begin play, waits for the first day_state without
 * blocking, then each tick captures one frame and waits for its ack (FSimLockstep). Day states redraw the
 * lesions. With an ASprayRobot in the level the robot takes the camera rig and follows its scan route (one step before
 * each capture) and runs the commands; without one, commands are answered "not simulated".
 * Command line: -SimBridgeQuitAfter=N quits after N acked frames (not in the editor); add -SimBridgeShot to save
 * Saved/Screenshots/SimBridge_frame_<id>.png with the overlay first.
 */
UCLASS()
class GREENHOUSESIM_API USimLockstepSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual ETickableTickType GetTickableTickType() const override { return ETickableTickType::Conditional; }
	virtual bool IsTickable() const override { return Lockstep.IsValid(); }

	/** Null when the link is off or no rig is in the level. */
	const FSimLockstep* GetLockstep() const { return Lockstep.Get(); }
	const FSimBridgeLink* GetLink() const { return Link.Get(); }
	/** The level's camera rig, also when the link is off. */
	ASimCameraRig* GetRig() const { return Rig.Get(); }
	/** The level's spraying robot while the link is up, or null. */
	ASprayRobot* GetRobot() const { return Robot.Get(); }
	/** Why there is no lockstep, or its state, for the debug overlay. */
	const FString& GetStatus() const { return Status; }

	/** Edge detections of each answered frame, for the debug overlay. */
	FOnSimDetections OnDetections;

private:
	bool MakeFrame(int64 FrameId, int32 SimDay, FFrameMsg& OutFrame, FGroundTruthMsg& OutGroundTruth);
	void StartFixedStep();
	void RestoreTimeStep();

	TWeakObjectPtr<ASimCameraRig> Rig;
	TWeakObjectPtr<ALesionManager> Lesions;
	TWeakObjectPtr<ASprayRobot> Robot;
	TUniquePtr<FSimBridgeLink> Link;
	TUniquePtr<FSimLockstep> Lockstep;
	float FixedFrameRate = 30.f;
	int32 QuitAfterFrames = 0;
	/** -PointCloudDir=<dir> (relative to the project folder): write FPointCloudExporter clouds there at each day state. */
	FString PointCloudDir;
	int32 PointCloudPoints = 0;
	int32 QuitInTicks = 0;
	bool bFixedStep = false;
	FString Status = TEXT("no camera rig in this level");
	bool bSavedUseFixedTimeStep = false;
	double SavedFixedDeltaTime = 0.0;
};
