#include "SprayRobot.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "LesionManager.h"
#include "RobotConfig.h"
#include "SimCameraRig.h"
#include "SimFrame.h"
#include "UObject/ConstructorHelpers.h"
#include "UrArm.h"

DEFINE_LOG_CATEGORY_STATIC(LogSprayRobot, Log, All);

namespace
{
	constexpr double CartTopCm = 25.0; // cart deck on the pipe rail (pipes at 10 cm, 5 cm thick)
	constexpr double FloorClearanceCm = 5.0; // every joint stays this far above the floor
	constexpr int32 RollSteps = 12; // nozzle roll tried every 30 degrees

	const URobotConfig& ConfigOf(const ASprayRobot& Robot)
	{
		return Robot.Config ? *Robot.Config : *GetDefault<URobotConfig>();
	}

	UStaticMeshComponent* MakeMesh(AActor* Owner, const TCHAR* Name, USceneComponent* Parent, UStaticMesh* Mesh)
	{
		UStaticMeshComponent* Component = Owner->CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Component->SetupAttachment(Parent);
		Component->SetStaticMesh(Mesh);
		Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Component->SetGenerateOverlapEvents(false);
		Component->SetMobility(EComponentMobility::Movable);
		return Component;
	}
}

ASprayRobot::ASprayRobot()
{
	PrimaryActorTick.bCanEverTick = false;
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cylinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cone(TEXT("/Engine/BasicShapes/Cone.Cone"));

	Rail = CreateDefaultSubobject<USceneComponent>(TEXT("Rail"));
	Rail->SetMobility(EComponentMobility::Movable);
	RootComponent = Rail;
	Cart = CreateDefaultSubobject<USceneComponent>(TEXT("Cart"));
	Cart->SetupAttachment(Rail);
	Cart->SetMobility(EComponentMobility::Movable);
	CartBody = MakeMesh(this, TEXT("CartBody"), Cart, Cube.Object);
	CartBody->SetRelativeTransform(FTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, CartTopCm - 5.0), FVector(0.6, 0.55, 0.1)));
	LiftColumn = MakeMesh(this, TEXT("LiftColumn"), Cart, Cube.Object);
	Base = CreateDefaultSubobject<USceneComponent>(TEXT("Base"));
	Base->SetupAttachment(Cart);
	Base->SetMobility(EComponentMobility::Movable);
	for (int32 I = 0; I < NumLinks; ++I)
	{
		Links.Add(MakeMesh(this, *FString::Printf(TEXT("Link%d"), I), Base, nullptr));
	}
	Nozzle = CreateDefaultSubobject<USceneComponent>(TEXT("Nozzle"));
	Nozzle->SetupAttachment(Base);
	Nozzle->SetMobility(EComponentMobility::Movable);
	NozzleBody = MakeMesh(this, TEXT("NozzleBody"), Nozzle, Cylinder.Object);
	// A 1.5 cm wide, 8 cm long tube ending at the nozzle point (the cylinder is 100 units along Z, pivot in the middle).
	NozzleBody->SetRelativeTransform(FTransform(FRotator(90.0, 0.0, 0.0), FVector(-4.0, 0.0, 0.0), FVector(0.015, 0.015, 0.08)));
	CameraMount = CreateDefaultSubobject<USceneComponent>(TEXT("CameraMount"));
	CameraMount->SetupAttachment(Base);
	CameraMount->SetMobility(EComponentMobility::Movable);
	SprayCone = MakeMesh(this, TEXT("SprayCone"), Rail, Cone.Object);
	SprayCone->SetUsingAbsoluteLocation(true);
	SprayCone->SetUsingAbsoluteRotation(true);
	SprayCone->SetUsingAbsoluteScale(true);
	SprayCone->bHiddenInSceneCapture = true; // the robot camera does not see it (ground truth does not know it either)
	SprayCone->SetCastShadow(false);
	SprayCone->SetVisibility(false);
}

void ASprayRobot::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyConfig();
	Park();
}

void ASprayRobot::BeginPlay()
{
	Super::BeginPlay();
	ApplyConfig();
	if (!bScanning)
	{
		Park();
	}
}

void ASprayRobot::ApplyConfig()
{
	const URobotConfig& Cfg = ConfigOf(*this);
	for (int32 I = 0; I < NumLinks; ++I)
	{
		Links[I]->SetStaticMesh(Cfg.LinkMeshes.IsValidIndex(I) ? Cfg.LinkMeshes[I].Get() : nullptr);
	}
	if (Cfg.SprayMesh)
	{
		SprayCone->SetStaticMesh(Cfg.SprayMesh);
	}
	if (Cfg.SprayMaterial)
	{
		SprayCone->SetMaterial(0, Cfg.SprayMaterial);
	}
}

void ASprayRobot::SetJoints(const double Q[6])
{
	FMemory::Memcpy(Joints, Q, sizeof(Joints));
	const URobotConfig& Cfg = ConfigOf(*this);
	FRigid Frames[7];
	Cfg.Arm().Forward(Joints, Frames);
	for (int32 I = 0; I < NumLinks; ++I)
	{
		Links[I]->SetRelativeTransform(SimFrame::RosToUnreal(Frames[I].ToTransform()));
	}
	const FTransform Flange = SimFrame::RosToUnreal(Frames[6].ToTransform());
	Nozzle->SetRelativeTransform(Cfg.NozzleOffset * Flange);
	CameraMount->SetRelativeTransform(Cfg.CameraOffset * Flange);
}

void ASprayRobot::GetJoints(double OutQ[6]) const
{
	FMemory::Memcpy(OutQ, Joints, sizeof(Joints));
}

void ASprayRobot::SetCart(double CartXCm, double LiftCm)
{
	const URobotConfig& Cfg = ConfigOf(*this);
	CartX = CartXCm;
	Lift = FMath::Clamp(LiftCm, 0.0, Cfg.LiftMaxCm);
	Cart->SetRelativeLocation(FVector(CartX, 0.0, 0.0));
	const double BaseZ = Cfg.CartHeightCm + Lift;
	Base->SetRelativeLocation(FVector(0.0, 0.0, BaseZ));
	const double Column = FMath::Max(BaseZ - CartTopCm, 1.0);
	LiftColumn->SetRelativeTransform(FTransform(FRotator::ZeroRotator, FVector(0.0, 0.0, CartTopCm + Column / 2.0), FVector(0.16, 0.16, Column / 100.0)));
}

void ASprayRobot::Park()
{
	const URobotConfig& Cfg = ConfigOf(*this);
	SetCart(Cfg.ParkCartXCm, 0.0);
	double Q[6] = {};
	for (int32 I = 0; I < 6 && I < Cfg.ParkJointsDeg.Num(); ++I)
	{
		Q[I] = FMath::DegreesToRadians(Cfg.ParkJointsDeg[I]);
	}
	SetJoints(Q);
}

FTransform ASprayRobot::GetFlangeTransform() const
{
	FRigid Frames[7];
	ConfigOf(*this).Arm().Forward(Joints, Frames);
	return SimFrame::RosToUnreal(Frames[6].ToTransform()) * Base->GetComponentTransform();
}

FTransform ASprayRobot::GetNozzleTransform() const
{
	return Nozzle->GetComponentTransform();
}

FTransform ASprayRobot::GetCameraTransform() const
{
	return CameraMount->GetComponentTransform();
}

FTransform ASprayRobot::BaseTransformFor(double CartXCm, double LiftCm) const
{
	const URobotConfig& Cfg = ConfigOf(*this);
	const double ClampedLift = FMath::Clamp(LiftCm, 0.0, Cfg.LiftMaxCm);
	return FTransform(FVector(CartXCm, 0.0, Cfg.CartHeightCm + ClampedLift)) * Rail->GetComponentTransform();
}

bool ASprayRobot::AboveFloor(const double Q[6], const FTransform& BaseWorld) const
{
	FRigid Frames[7];
	ConfigOf(*this).Arm().Forward(Q, Frames);
	const double FloorZ = Rail->GetComponentLocation().Z;
	for (int32 I = 1; I < 7; ++I)
	{
		if (BaseWorld.TransformPosition(SimFrame::RosToUnrealPosition(Frames[I].T)).Z < FloorZ + FloorClearanceCm)
		{
			return false;
		}
	}
	return true;
}

bool ASprayRobot::MoveCameraTo(const FTransform& CameraWorld, FString& OutDetail)
{
	const URobotConfig& Cfg = ConfigOf(*this);
	const FTransform BaseWorld = Base->GetComponentTransform();
	const FTransform FlangeWorld = Cfg.CameraOffset.Inverse() * CameraWorld;
	const FRigid Target = FRigid::FromTransform(SimFrame::UnrealToRos(FlangeWorld.GetRelativeTransform(BaseWorld)));
	double Min[6], Max[6], Q[6];
	Cfg.JointLimits(Min, Max);
	if (!Cfg.Arm().Solve(Target, Joints, Min, Max, Q))
	{
		OutDetail = FString::Printf(TEXT("camera pose %s is out of the arm's reach or joint limits"), *CameraWorld.GetLocation().ToString());
		return false;
	}
	if (!AboveFloor(Q, BaseWorld))
	{
		OutDetail = TEXT("the arm would go through the floor");
		return false;
	}
	SetJoints(Q);
	return true;
}

bool ASprayRobot::MoveNozzleTo(const FTransform& NozzleWorld, FString& OutDetail)
{
	const URobotConfig& Cfg = ConfigOf(*this);
	const FUrArm Arm = Cfg.Arm();
	double Min[6], Max[6];
	Cfg.JointLimits(Min, Max);
	const FTransform FlangeFromNozzle = Cfg.NozzleOffset.Inverse();

	// The current lift first, then lifts that put the base near the target's height (the arm reaches furthest sideways
	// at its shoulder's height).
	const double NeedLift = NozzleWorld.GetLocation().Z - Rail->GetComponentLocation().Z - Cfg.CartHeightCm;
	TArray<double> Lifts = {Lift};
	for (const double Offset : {-20.0, -50.0, 10.0, -80.0})
	{
		Lifts.AddUnique(FMath::Clamp(NeedLift + Offset, 0.0, Cfg.LiftMaxCm));
	}
	for (const double CandidateLift : Lifts)
	{
		const FTransform BaseWorld = BaseTransformFor(CartX, CandidateLift);
		double Best[6];
		double BestCost = TNumericLimits<double>::Max();
		for (int32 Step = 0; Step < RollSteps; ++Step)
		{
			const FTransform Rolled = FTransform(FQuat(FVector::XAxisVector, 2.0 * UE_DOUBLE_PI * Step / RollSteps)) * NozzleWorld;
			const FTransform FlangeWorld = FlangeFromNozzle * Rolled;
			const FRigid Target = FRigid::FromTransform(SimFrame::UnrealToRos(FlangeWorld.GetRelativeTransform(BaseWorld)));
			double Q[6];
			if (!Arm.Solve(Target, Joints, Min, Max, Q) || !AboveFloor(Q, BaseWorld))
			{
				continue;
			}
			double Cost = 0.0;
			for (int32 J = 0; J < 6; ++J)
			{
				Cost += FMath::Square(Q[J] - Joints[J]);
			}
			if (Cost < BestCost)
			{
				BestCost = Cost;
				FMemory::Memcpy(Best, Q, sizeof(Q));
			}
		}
		if (BestCost < TNumericLimits<double>::Max())
		{
			SetCart(CartX, CandidateLift);
			SetJoints(Best);
			return true;
		}
	}
	OutDetail = FString::Printf(TEXT("nozzle target %s is out of the arm's reach from cart x %.0f cm"), *NozzleWorld.GetLocation().ToString(), CartX);
	return false;
}

bool ASprayRobot::SprayHitPoint(FVector& OutHit) const
{
	const UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}
	const FTransform NozzleWorld = GetNozzleTransform();
	const FVector Start = NozzleWorld.GetLocation();
	const FVector End = Start + NozzleWorld.GetRotation().GetAxisX() * ConfigOf(*this).SprayRangeCm;
	FCollisionQueryParams Query(SCENE_QUERY_STAT(SprayHit), /*bTraceComplex=*/false);
	Query.AddIgnoredActor(this);
	if (const ASimCameraRig* Rig = CameraRig.Get())
	{
		Query.AddIgnoredActor(Rig);
	}
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Query))
	{
		return false;
	}
	OutHit = Hit.ImpactPoint;
	return true;
}

FCommandResultMsg ASprayRobot::ExecuteCommand(const FCommandMsg& Command, const ALesionManager* Lesions, double FrameRate)
{
	FCommandResultMsg Result;
	if (Command.bHasArmTarget && !Command.bHasNozzleTarget)
	{
		Result.Detail = TEXT("arm_target is not supported; send nozzle_target");
		return Result;
	}
	if (Command.bHasNozzleTarget)
	{
		const FTransform RosPose(Command.NozzleTarget.Orientation.GetNormalized(), Command.NozzleTarget.Position);
		FString Detail;
		if (!MoveNozzleTo(SimFrame::RosOpticalToUnrealCamera(RosPose), Detail))
		{
			++Unreachable;
			Result.Detail = TEXT("unreachable: ") + Detail;
			UE_LOG(LogSprayRobot, Display, TEXT("command %lld: %s"), Command.CommandId, *Result.Detail);
			return Result;
		}
	}
	if (Command.bSpray)
	{
		++Sprays;
		FVector Hit = FVector::ZeroVector;
		const bool bLanded = SprayHitPoint(Hit);
		if (bLanded && Lesions)
		{
			const TArray<const AActor*> Ignore = {this, CameraRig.Get()};
			Result.HitLesionIds = Lesions->LesionsInSpray(GetNozzleTransform().GetLocation(), Hit, ConfigOf(*this).SprayRadiusMm / 10.0, Ignore);
		}
		FString HitIds;
		for (const int64 Id : Result.HitLesionIds)
		{
			HitIds += FString::Printf(TEXT(" %lld"), Id);
		}
		UE_LOG(LogSprayRobot, Display, TEXT("command %lld: nozzle at %s, spray %s, hit lesions:%s"), Command.CommandId,
			*GetNozzleTransform().GetLocation().ToString(), bLanded ? *FString::Printf(TEXT("lands %.1f cm out at %s"), FVector::Dist(Hit, GetNozzleTransform().GetLocation()), *Hit.ToString()) : TEXT("reaches nothing"),
			HitIds.IsEmpty() ? TEXT(" none") : *HitIds);
		ShowSpray(GetNozzleTransform(), Command.SprayDurationS, FrameRate);
	}
	Result.bOk = true;
	return Result;
}

void ASprayRobot::ShowSpray(const FTransform& NozzleWorld, double DurationS, double FrameRate)
{
	const UStaticMesh* Mesh = SprayCone->GetStaticMesh();
	if (!Mesh)
	{
		return;
	}
	// Fit the cone mesh (apex at its top, +Z) between the nozzle and the spray's range, opening along the nozzle's X.
	const URobotConfig& Cfg = ConfigOf(*this);
	const FBox Box = Mesh->GetBoundingBox();
	const double Height = FMath::Max(Box.Max.Z - Box.Min.Z, 1.0);
	const double Radius = FMath::Max(Box.GetExtent().X, 0.5);
	const FVector Scale(Cfg.SprayRangeCm * FMath::Tan(FMath::DegreesToRadians(Cfg.SprayConeHalfAngleDeg)) / Radius,
		Cfg.SprayRangeCm * FMath::Tan(FMath::DegreesToRadians(Cfg.SprayConeHalfAngleDeg)) / Radius, Cfg.SprayRangeCm / Height);
	// Pitch 90 turns the mesh's +Z onto -X, so the apex (top) points back at the nozzle.
	const FTransform Local(FRotator(90.0, 0.0, 0.0), FVector(Box.Max.Z * Scale.Z, 0.0, 0.0), Scale);
	SprayCone->SetWorldTransform(Local * NozzleWorld);
	SprayCone->SetVisibility(true);
	SprayFramesLeft = FMath::Max(1, FMath::CeilToInt(DurationS * FrameRate));
}

FTransform ASprayRobot::ScanCameraTransform(int32 Index) const
{
	const URobotConfig& Cfg = ConfigOf(*this);
	if (!Cfg.ScanPoses.IsValidIndex(Index))
	{
		return GetCameraTransform();
	}
	const FRobotScanPose& Pose = Cfg.ScanPoses[Index];
	const FTransform BaseWorld = BaseTransformFor(Pose.CartXCm, Pose.LiftCm);
	const FQuat Facing = GetActorQuat() * FRotator(Pose.PitchDeg, 90.0, 0.0).Quaternion(); // towards the row (actor +Y)
	return FTransform(Facing, BaseWorld.TransformPosition(Pose.CameraCm));
}

void ASprayRobot::StartScan(ASimCameraRig* Rig)
{
	CameraRig = Rig;
	if (Rig && Rig->GetRootComponent())
	{
		Rig->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		Rig->AttachToComponent(CameraMount, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	}
	bScanning = true;
	ScanIndex = 0;
	FramesAtStop = 0;
	bHasScanJoints = false;
	UE_LOG(LogSprayRobot, Display, TEXT("scanning: %d stops, camera rig %s"), ConfigOf(*this).ScanPoses.Num(), Rig ? *Rig->GetName() : TEXT("none"));
}

void ASprayRobot::StopScan()
{
	if (ASimCameraRig* Rig = CameraRig.Get())
	{
		Rig->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	}
	CameraRig = nullptr;
	bScanning = false;
	bHasScanJoints = false;
	Park();
}

void ASprayRobot::PrepareFrame()
{
	if (SprayFramesLeft > 0 && --SprayFramesLeft == 0)
	{
		SprayCone->SetVisibility(false);
	}
	const URobotConfig& Cfg = ConfigOf(*this);
	if (!bScanning || Cfg.ScanPoses.IsEmpty())
	{
		return;
	}
	if (FramesAtStop >= Cfg.ScanPoses[ScanIndex].Frames)
	{
		ScanIndex = (ScanIndex + 1) % Cfg.ScanPoses.Num();
		FramesAtStop = 0;
	}
	const FRobotScanPose& Pose = Cfg.ScanPoses[ScanIndex];
	SetCart(Pose.CartXCm, Pose.LiftCm);
	FString Detail;
	if (bHasScanJoints)
	{
		SetJoints(ScanJoints);
	}
	if (MoveCameraTo(ScanCameraTransform(ScanIndex), Detail))
	{
		GetJoints(ScanJoints);
		bHasScanJoints = true;
	}
	else if (FramesAtStop == 0)
	{
		UE_LOG(LogSprayRobot, Warning, TEXT("scan stop %d: %s"), ScanIndex, *Detail);
	}
	++FramesAtStop;
}
