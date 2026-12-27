#include "SimLockstepSubsystem.h"

#include "EngineUtils.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#include "LesionManager.h"
#include "PointCloudExporter.h"
#include "SimBridgeLink.h"
#include "SimBridgeSettings.h"
#include "SimCameraRig.h"
#include "SimMessageBuilder.h"
#include "SprayRobot.h"

DEFINE_LOG_CATEGORY_STATIC(LogSimLockstep, Log, All);

bool USimLockstepSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

void USimLockstepSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	const USimBridgeSettings* Settings = GetDefault<USimBridgeSettings>();
	if (!Settings->bEnabled || FParse::Param(FCommandLine::Get(), TEXT("NoSimBridge")))
	{
		UE_LOG(LogSimLockstep, Display, TEXT("SimBridge is off"));
		Status = TEXT("SimBridge off");
		TActorIterator<ASimCameraRig> It(&InWorld);
		Rig = It ? *It : nullptr; // the overlay still shows the camera view
		return;
	}
	TActorIterator<ASimCameraRig> RigIt(&InWorld);
	TActorIterator<ALesionManager> LesionIt(&InWorld);
	if (!RigIt || !LesionIt)
	{
		return; // not a greenhouse level (test worlds, menus)
	}
	Rig = *RigIt;
	Lesions = *LesionIt;

	FString Error;
	Link = FSimBridgeLink::Bind(Settings->SimToEdgeBind, Settings->EdgeToSimBind, Error);
	if (!Link)
	{
		UE_LOG(LogSimLockstep, Warning, TEXT("SimBridge link not started: %s"), *Error);
		Status = TEXT("link not started: ") + Error;
		return;
	}
	FixedFrameRate = Settings->FixedFrameRate;
	FParse::Value(FCommandLine::Get(), TEXT("SimBridgeQuitAfter="), QuitAfterFrames);
	if (FParse::Value(FCommandLine::Get(), TEXT("PointCloudDir="), PointCloudDir) && !PointCloudDir.IsEmpty())
	{
		PointCloudDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), PointCloudDir);
		PointCloudPoints = FPointCloudExporter::DefaultPointsPerPlant;
		FParse::Value(FCommandLine::Get(), TEXT("PointCloudPoints="), PointCloudPoints);
		UE_LOG(LogSimLockstep, Display, TEXT("SimBridge: point clouds (%d points per plant) go to %s"), PointCloudPoints, *PointCloudDir);
	}

	FSimLockstep::FCallbacks Callbacks;
	Callbacks.MakeFrame = [this](int64 FrameId, int32 SimDay, FFrameMsg& OutFrame, FGroundTruthMsg& OutGroundTruth)
	{
		return MakeFrame(FrameId, SimDay, OutFrame, OutGroundTruth);
	};
	Callbacks.OnDayState = [this](const FDayStateMsg& DayState)
	{
		if (ALesionManager* Manager = Lesions.Get())
		{
			Manager->ApplyDayState(DayState);
		}
		if (!PointCloudDir.IsEmpty())
		{
			FString Error;
			const int32 Files = FPointCloudExporter::ExportDay(GetWorld(), PointCloudDir, DayState, PointCloudPoints, Error);
			if (!Error.IsEmpty())
			{
				UE_LOG(LogSimLockstep, Warning, TEXT("SimBridge: day %d point clouds: %s"), DayState.SimDay, *Error);
			}
			UE_LOG(LogSimLockstep, Log, TEXT("SimBridge: day %d: %d point clouds written"), DayState.SimDay, Files);
		}
		if (ASprayRobot* SprayRobot = Robot.Get(); SprayRobot && !SprayRobot->IsScanning())
		{
			SprayRobot->StartScan(Rig.Get());
		}
		StartFixedStep();
	};
	Callbacks.OnDetections = [this](const FDetectionsMsg& Detections) { OnDetections.Broadcast(Detections); };
	Callbacks.OnCommand = [this](const FCommandMsg& Command)
	{
		if (ASprayRobot* SprayRobot = Robot.Get())
		{
			return SprayRobot->ExecuteCommand(Command, Lesions.Get(), FixedFrameRate);
		}
		FCommandResultMsg Result;
		Result.bOk = false;
		Result.Detail = TEXT("spraying is not simulated yet");
		return Result;
	};
	Lockstep = MakeUnique<FSimLockstep>(*Link, MoveTemp(Callbacks), Settings->AckTimeoutS);
	if (TActorIterator<ASprayRobot> RobotIt(&InWorld); RobotIt)
	{
		Robot = *RobotIt; // takes the camera when the edge connects (first day_state), not before
	}
	Status = TEXT("waiting for the edge");
	UE_LOG(LogSimLockstep, Display, TEXT("SimBridge bound: sim->edge %s, edge->sim %s; waiting for the edge's first day_state"),
		*Link->SimToEdgeEndpoint(), *Link->EdgeToSimEndpoint());
}

void USimLockstepSubsystem::Deinitialize()
{
	Lockstep.Reset();
	Link.Reset();
	RestoreTimeStep();
	Super::Deinitialize();
}

void USimLockstepSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!Lockstep || !Rig.IsValid())
	{
		return;
	}
	if (QuitInTicks > 0)
	{
		// Quitting: no more frames, or the next one waits for an ack the stopped edge never sends.
		if (--QuitInTicks == 0)
		{
			FPlatformMisc::RequestExit(false, TEXT("SimBridgeQuitAfter"));
		}
		return;
	}
	const FSimLockstep::EStep Step = Lockstep->Step();
	Status = !Lockstep->HasDayState() ? TEXT("waiting for the edge")
		: Step == FSimLockstep::EStep::TimedOut ? FString::Printf(TEXT("edge silent, resent frame %lld"), Lockstep->GetFrameId())
		: TEXT("lockstep");
	if (Step == FSimLockstep::EStep::NoFrame)
	{
		UE_LOG(LogSimLockstep, Warning, TEXT("frame %lld: capture failed, trying again next tick"), Lockstep->GetFrameId());
	}
	if (Step == FSimLockstep::EStep::Acked && QuitAfterFrames > 0 && Lockstep->NumAcked() >= QuitAfterFrames && !GIsEditor)
	{
		UE_LOG(LogSimLockstep, Display, TEXT("SimBridge: %d frames acked (%d resends), quitting (-SimBridgeQuitAfter)"),
			Lockstep->NumAcked(), Lockstep->NumResends());
		QuitAfterFrames = 0;
		QuitInTicks = 1;
		if (FParse::Param(FCommandLine::Get(), TEXT("SimBridgeShot")))
		{
			const FString Path = FPaths::ProjectSavedDir() / FString::Printf(TEXT("Screenshots/SimBridge_frame_%06lld.png"), Lockstep->GetFrameId() - 1);
			FScreenshotRequest::RequestScreenshot(Path, /*bShowUI=*/true, /*bAddFilenameSuffix=*/false);
			UE_LOG(LogSimLockstep, Display, TEXT("SimBridge: screenshot %s"), *Path);
			QuitInTicks = 3; // the screenshot is written at the end of a rendered frame
		}
	}
}

TStatId USimLockstepSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USimLockstepSubsystem, STATGROUP_Tickables);
}

bool USimLockstepSubsystem::MakeFrame(int64 FrameId, int32 SimDay, FFrameMsg& OutFrame, FGroundTruthMsg& OutGroundTruth)
{
	ASimCameraRig* Camera = Rig.Get();
	ALesionManager* Manager = Lesions.Get();
	if (!Camera || !Manager)
	{
		return false;
	}
	ASprayRobot* SprayRobot = Robot.Get();
	if (SprayRobot)
	{
		SprayRobot->PrepareFrame();
	}
	const FSimCapture Capture = Camera->CaptureFrame(int32(FrameId));
	if (!Capture.IsValid())
	{
		return false;
	}
	OutFrame = FSimMessageBuilder::MakeFrame(Capture, SimDay, GetWorld()->GetTimeSeconds());
	OutGroundTruth = FSimMessageBuilder::MakeGroundTruth(Capture, Manager->ComputeGroundTruth(Camera->RgbCapture, {Camera, SprayRobot}));
	return true;
}

void USimLockstepSubsystem::StartFixedStep()
{
	if (bFixedStep)
	{
		return;
	}
	bSavedUseFixedTimeStep = FApp::UseFixedTimeStep();
	SavedFixedDeltaTime = FApp::GetFixedDeltaTime();
	FApp::SetUseFixedTimeStep(true);
	FApp::SetFixedDeltaTime(1.0 / FixedFrameRate);
	bFixedStep = true;
	UE_LOG(LogSimLockstep, Display, TEXT("edge connected: lockstep at a fixed %.0f Hz step"), FixedFrameRate);
}

void USimLockstepSubsystem::RestoreTimeStep()
{
	if (bFixedStep)
	{
		FApp::SetUseFixedTimeStep(bSavedUseFixedTimeStep);
		FApp::SetFixedDeltaTime(SavedFixedDeltaTime);
		bFixedStep = false;
	}
}
