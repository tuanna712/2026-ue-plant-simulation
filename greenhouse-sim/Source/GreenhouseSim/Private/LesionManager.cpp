#include "LesionManager.h"

#include "CollisionQueryParams.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Dom/JsonObject.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "PlantIdentityComponent.h"
#include "TomatoPlant.h"

DEFINE_LOG_CATEGORY_STATIC(LogLesions, Log, All);

namespace
{
	const FName LesionRTParam(TEXT("LesionRT"));
	const FName LesionAmountParam(TEXT("LesionAmount"));
	constexpr int32 RingSamples[] = {1, 8, 16}; // centre, half radius, edge
	constexpr double RingRadius[] = {0.0, 0.5, 1.0};
	constexpr double OcclusionToleranceCm = 0.3;

	bool ParseStage(const FString& Text, ELesionStage& OutStage)
	{
		if (Text == TEXT("latent")) { OutStage = ELesionStage::Latent; return true; }
		if (Text == TEXT("active")) { OutStage = ELesionStage::Active; return true; }
		if (Text == TEXT("controlled")) { OutStage = ELesionStage::Controlled; return true; }
		return false;
	}

	bool ParseLesion(const TSharedPtr<FJsonObject>& Json, FLesionState& Out, FString& OutError)
	{
		const TArray<TSharedPtr<FJsonValue>>* Uv = nullptr;
		FString Stage;
		double RadiusMm = 0.0;
		if (!Json || !Json->TryGetNumberField(TEXT("lesion_id"), Out.LesionId) || !Json->TryGetNumberField(TEXT("plant_id"), Out.PlantId)
			|| !Json->TryGetNumberField(TEXT("leaf_id"), Out.LeafId) || !Json->TryGetArrayField(TEXT("uv"), Uv) || Uv->Num() != 2
			|| !Json->TryGetNumberField(TEXT("radius_mm"), RadiusMm) || !Json->TryGetStringField(TEXT("stage"), Stage))
		{
			OutError = TEXT("lesion needs lesion_id, plant_id, leaf_id, uv [u, v], radius_mm, stage");
			return false;
		}
		if (!ParseStage(Stage, Out.Stage))
		{
			OutError = FString::Printf(TEXT("unknown lesion stage '%s'"), *Stage);
			return false;
		}
		Out.Uv = FVector2D((*Uv)[0]->AsNumber(), (*Uv)[1]->AsNumber());
		Out.RadiusMm = RadiusMm;
		Json->TryGetBoolField(TEXT("sprayed"), Out.bSprayed);
		return true;
	}

	double PolygonArea(const TArray<FVector2D>& Points)
	{
		double Twice = 0.0;
		for (int32 I = 0; I < Points.Num(); ++I)
		{
			const FVector2D& A = Points[I];
			const FVector2D& B = Points[(I + 1) % Points.Num()];
			Twice += A.X * B.Y - B.X * A.Y;
		}
		return FMath::Abs(Twice) / 2.0;
	}
}

bool FGroundTruthView::Project(const FVector& WorldPoint, FVector2D& OutPixel) const
{
	const FVector Cam = Pose.InverseTransformPositionNoScale(WorldPoint); // X forward, Y right, Z up
	if (Cam.X <= KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const double Focal = (Width / 2.0) / FMath::Tan(FMath::DegreesToRadians(HorizontalFovDeg / 2.0));
	OutPixel = FVector2D(Width / 2.0 + Focal * Cam.Y / Cam.X, Height / 2.0 - Focal * Cam.Z / Cam.X);
	return true;
}

ALesionManager::ALesionManager()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void ALesionManager::BeginPlay()
{
	Super::BeginPlay();
	if (bApplyScheduleOnBeginPlay)
	{
		FDayStateMsg Day;
		FString Error;
		if (LoadScheduleDay(SchedulePath.IsEmpty() ? DefaultSchedulePath() : SchedulePath, ScheduleDay, Day, Error))
		{
			ApplyDayState(Day);
		}
		else
		{
			UE_LOG(LogLesions, Warning, TEXT("Lesion schedule not applied: %s"), *Error);
		}
	}
}

TMap<int32, ALesionManager::FLeafletRef> ALesionManager::FindLeaflets() const
{
	TMap<int32, FLeafletRef> Leaflets;
	for (TActorIterator<ATomatoPlant> It(GetWorld()); It; ++It)
	{
		for (const FLeafletInfo& Info : It->Identity->Leaflets)
		{
			if (Info.Component && Info.LeafId > 0)
			{
				Leaflets.Add(Info.LeafId, {*It, Info.Component.Get()});
			}
		}
	}
	return Leaflets;
}

UMaterialInstanceDynamic* ALesionManager::LeafletMaterial(UPrimitiveComponent* Leaflet)
{
	if (TObjectPtr<UMaterialInstanceDynamic>* Existing = Materials.Find(Leaflet))
	{
		if (Leaflet->GetMaterial(0) == *Existing)
		{
			return *Existing;
		}
	}
	UMaterialInterface* Base = Leaflet->GetMaterial(0);
	if (!Base)
	{
		return nullptr;
	}
	UMaterialInstanceDynamic* Instance = Cast<UMaterialInstanceDynamic>(Base);
	if (!Instance || Instance->GetOuter() != Leaflet)
	{
		// A shared dynamic instance (the plant's tinted fallback) cannot be a parent: copy it onto its parent instead.
		UMaterialInstanceDynamic* Shared = Instance;
		Instance = UMaterialInstanceDynamic::Create(Shared ? Shared->Parent.Get() : Base, Leaflet);
		if (Shared)
		{
			Instance->CopyParameterOverrides(Shared);
		}
	}
	for (int32 Slot = 0; Slot < Leaflet->GetNumMaterials(); ++Slot)
	{
		Leaflet->SetMaterial(Slot, Instance); // both faces of the leaflet
	}
	Materials.Add(Leaflet, Instance);
	return Instance;
}

void ALesionManager::ApplyDayState(const FDayStateMsg& InDayState)
{
	DayState = InDayState;
	const TMap<int32, FLeafletRef> Leaflets = FindLeaflets();

	TMap<int32, TArray<const FLesionState*>> ByLeaf;
	for (const FLesionState& Lesion : DayState.Lesions)
	{
		if (!Lesion.IsVisible())
		{
			continue;
		}
		const FLeafletRef* Leaflet = Leaflets.Find(Lesion.LeafId);
		if (!Leaflet)
		{
			UE_LOG(LogLesions, Warning, TEXT("Lesion %d: no leaflet %d in the level"), Lesion.LesionId, Lesion.LeafId);
			continue;
		}
		ByLeaf.FindOrAdd(Lesion.LeafId).Add(&Lesion);
	}

	// Leaflets that no longer show lesions go back to healthy.
	for (auto It = RenderTargets.CreateIterator(); It; ++It)
	{
		if (!ByLeaf.Contains(It.Key()))
		{
			if (const FLeafletRef* Leaflet = Leaflets.Find(It.Key()))
			{
				if (UMaterialInstanceDynamic* Instance = LeafletMaterial(Leaflet->Component))
				{
					Instance->SetScalarParameterValue(LesionAmountParam, 0.f);
				}
			}
			It.RemoveCurrent();
		}
	}

	for (const TPair<int32, TArray<const FLesionState*>>& Pair : ByLeaf)
	{
		const FLeafletRef& Leaflet = Leaflets[Pair.Key];
		TObjectPtr<UTextureRenderTarget2D>& Target = RenderTargets.FindOrAdd(Pair.Key);
		if (!Target)
		{
			Target = NewObject<UTextureRenderTarget2D>(this);
			Target->RenderTargetFormat = RTF_RGBA8_SRGB;
			Target->ClearColor = FLinearColor::Transparent;
			Target->InitAutoFormat(RenderTargetSize, RenderTargetSize);
			Target->UpdateResourceImmediate(true);
		}
		DrawLesions(Target, Pair.Value, Leaflet.Plant->LeafletMmPerUv(Pair.Key));
		if (UMaterialInstanceDynamic* Instance = LeafletMaterial(Leaflet.Component))
		{
			Instance->SetTextureParameterValue(LesionRTParam, Target);
			Instance->SetScalarParameterValue(LesionAmountParam, 1.f);
		}
	}
}

void ALesionManager::DrawLesions(UTextureRenderTarget2D* Target, const TArray<const FLesionState*>& Lesions, const FVector2D& MmPerUv)
{
	if (!FApp::CanEverRender() || Stamps.IsEmpty())
	{
		return; // headless (-nullrhi) or no stamps: keep the bookkeeping, skip the pixels
	}
	UKismetRenderingLibrary::ClearRenderTarget2D(this, Target, FLinearColor::Transparent);
	UCanvas* Canvas = nullptr;
	FVector2D CanvasSize;
	FDrawToRenderTargetContext Context;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, Target, Canvas, CanvasSize, Context);
	if (!Canvas)
	{
		return;
	}
	for (const FLesionState* Lesion : Lesions)
	{
		UTexture2D* Stamp = Stamps[Lesion->LesionId % Stamps.Num()];
		if (!Stamp)
		{
			continue;
		}
		const double StampMm = 2.0 * Lesion->RadiusMm / StampOpaqueFraction;
		const FVector2D Size(StampMm / MmPerUv.X * CanvasSize.X, StampMm / MmPerUv.Y * CanvasSize.Y);
		const FVector2D Centre(Lesion->Uv.X * CanvasSize.X, Lesion->Uv.Y * CanvasSize.Y);
		// Flip the stamp by lesion id so neighbours sharing a stamp still look different.
		const bool bFlipX = (Lesion->LesionId / Stamps.Num()) % 2 == 1;
		const bool bFlipY = (Lesion->LesionId / Stamps.Num() / 2) % 2 == 1;
		const FVector2D CoordPos(bFlipX ? 1.0 : 0.0, bFlipY ? 1.0 : 0.0);
		const FVector2D CoordSize(bFlipX ? -1.0 : 1.0, bFlipY ? -1.0 : 1.0);
		const FLinearColor Tint = Lesion->Stage == ELesionStage::Controlled ? ControlledTint : FLinearColor::White;
		Canvas->K2_DrawTexture(Stamp, Centre - Size / 2, Size, CoordPos, CoordSize, Tint, BLEND_Translucent);
	}
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Context);
}

TArray<FLesionGT> ALesionManager::ComputeGroundTruth(const FGroundTruthView& View, const TArray<const AActor*>& Ignore) const
{
	TArray<FLesionGT> Result;
	const UWorld* World = GetWorld();
	if (!World)
	{
		return Result;
	}
	const TMap<int32, FLeafletRef> Leaflets = FindLeaflets();
	// Simple collision: leaflets use their triangles as simple collision (bUseComplexAsSimpleCollision), and
	// static meshes (robot, cubes) are not guaranteed to carry complex collision data at runtime.
	FCollisionQueryParams Query(SCENE_QUERY_STAT(LesionGroundTruth), /*bTraceComplex=*/false);
	Query.AddIgnoredActors(Ignore);
	const FVector CameraPos = View.Pose.GetLocation();

	for (const FLesionState& Lesion : DayState.Lesions)
	{
		const FLeafletRef* Leaflet = Lesion.IsVisible() ? Leaflets.Find(Lesion.LeafId) : nullptr;
		if (!Leaflet)
		{
			continue;
		}
		const FVector2D SizeMm = Leaflet->Plant->LeafletMmPerUv(Lesion.LeafId); // mm per UV unit across (u) and along (v)
		int32 Total = 0;
		int32 Visible = 0;
		FBox2D Box(ForceInit);
		TArray<FVector2D> Edge; // projected outline (outer ring), for the area
		bool bEdgeComplete = true;
		for (int32 Ring = 0; Ring < UE_ARRAY_COUNT(RingSamples); ++Ring)
		{
			for (int32 K = 0; K < RingSamples[Ring]; ++K)
			{
				const double Angle = 2.0 * PI * K / RingSamples[Ring];
				const double Rmm = Lesion.RadiusMm * RingRadius[Ring];
				const FVector2D Uv(Lesion.Uv.X + Rmm * FMath::Cos(Angle) / SizeMm.X, Lesion.Uv.Y + Rmm * FMath::Sin(Angle) / SizeMm.Y);
				FVector Point;
				FVector2D Pixel;
				++Total;
				if (!Leaflet->Plant->LeafletWorldPoint(Lesion.LeafId, Uv, Point) || !View.Project(Point, Pixel))
				{
					bEdgeComplete &= Ring != UE_ARRAY_COUNT(RingSamples) - 1;
					continue;
				}
				if (Ring == UE_ARRAY_COUNT(RingSamples) - 1)
				{
					Edge.Add(Pixel);
				}
				if (Pixel.X < 0 || Pixel.Y < 0 || Pixel.X > View.Width || Pixel.Y > View.Height)
				{
					continue;
				}
				FHitResult Hit;
				const bool bBlocked = World->LineTraceSingleByChannel(Hit, CameraPos, Point, ECC_Visibility, Query);
				if (bBlocked && !(Hit.GetComponent() == Leaflet->Component && Hit.Distance >= FVector::Dist(CameraPos, Point) - OcclusionToleranceCm))
				{
					continue;
				}
				++Visible;
				Box += Pixel;
			}
		}
		if (Visible == 0)
		{
			continue;
		}
		const double OutlineArea = bEdgeComplete ? PolygonArea(Edge) : 0.0;
		FLesionGT& Gt = Result.AddDefaulted_GetRef();
		Gt.LesionId = Lesion.LesionId;
		Gt.PlantId = Lesion.PlantId;
		Gt.LeafId = Lesion.LeafId;
		Gt.Box = FVector4(FMath::Max(0.0, Box.Min.X - 0.5), FMath::Max(0.0, Box.Min.Y - 0.5),
			FMath::Min(double(View.Width), Box.Max.X + 0.5), FMath::Min(double(View.Height), Box.Max.Y + 0.5));
		const double BoxArea = (Gt.Box.Z - Gt.Box.X) * (Gt.Box.W - Gt.Box.Y);
		const double Area = OutlineArea > 0.0 ? OutlineArea * Visible / Total : BoxArea * PI / 4.0;
		Gt.SizePx = FMath::Max(1, FMath::RoundToInt(Area));
	}
	return Result;
}

TArray<FLesionGT> ALesionManager::ComputeGroundTruth(const USceneCaptureComponent2D* Capture, const TArray<const AActor*>& Ignore) const
{
	if (!Capture || !Capture->TextureTarget)
	{
		return {};
	}
	FGroundTruthView View;
	View.Pose = Capture->GetComponentTransform();
	View.HorizontalFovDeg = Capture->FOVAngle;
	View.Width = Capture->TextureTarget->SizeX;
	View.Height = Capture->TextureTarget->SizeY;
	return ComputeGroundTruth(View, Ignore);
}

bool ALesionManager::LesionWorldCenter(const FLesionState& Lesion, FVector& OutPoint) const
{
	const TMap<int32, FLeafletRef> Leaflets = FindLeaflets();
	const FLeafletRef* Leaflet = Leaflets.Find(Lesion.LeafId);
	return Leaflet && Leaflet->Plant->LeafletWorldPoint(Lesion.LeafId, Lesion.Uv, OutPoint);
}

TArray<int64> ALesionManager::LesionsInSpray(const FVector& NozzleCm, const FVector& HitCm, double RadiusCm, const TArray<const AActor*>& Ignore) const
{
	TArray<int64> Hits;
	const UWorld* World = GetWorld();
	if (!World)
	{
		return Hits;
	}
	const TMap<int32, FLeafletRef> Leaflets = FindLeaflets();
	FCollisionQueryParams Query(SCENE_QUERY_STAT(LesionSprayHit), /*bTraceComplex=*/false);
	Query.AddIgnoredActors(Ignore);
	for (const FLesionState& Lesion : DayState.Lesions)
	{
		const FLeafletRef* Leaflet = Leaflets.Find(Lesion.LeafId);
		FVector Center;
		if (!Leaflet || !Leaflet->Plant->LeafletWorldPoint(Lesion.LeafId, Lesion.Uv, Center) || FVector::Dist(Center, HitCm) > RadiusCm)
		{
			continue;
		}
		// The spray must get there: anything else in the way (another leaflet, a stem) catches it.
		FHitResult Hit;
		const bool bBlocked = World->LineTraceSingleByChannel(Hit, NozzleCm, Center, ECC_Visibility, Query);
		if (bBlocked && !(Hit.GetComponent() == Leaflet->Component && Hit.Distance >= FVector::Dist(NozzleCm, Center) - OcclusionToleranceCm))
		{
			continue;
		}
		Hits.Add(Lesion.LesionId);
	}
	Hits.Sort();
	return Hits;
}

UTextureRenderTarget2D* ALesionManager::GetLeafletRenderTarget(int32 LeafId) const
{
	const TObjectPtr<UTextureRenderTarget2D>* Target = RenderTargets.Find(LeafId);
	return Target ? Target->Get() : nullptr;
}

TArray<int32> ALesionManager::GetStampedLeafIds() const
{
	TArray<int32> Ids;
	RenderTargets.GetKeys(Ids);
	Ids.Sort();
	return Ids;
}

FString ALesionManager::DefaultSchedulePath()
{
	return FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectDir(), TEXT(".."), TEXT("greenhouse-edge"), TEXT("config"), TEXT("lesion_schedule.json")));
}

bool ALesionManager::LoadScheduleDay(const FString& Path, int32 SimDay, FDayStateMsg& OutDayState, FString& OutError)
{
	FString Text;
	if (!FFileHelper::LoadFileToString(Text, *Path))
	{
		OutError = FString::Printf(TEXT("cannot read %s"), *Path);
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Root) || !Root)
	{
		OutError = FString::Printf(TEXT("%s is not valid JSON"), *Path);
		return false;
	}
	const TArray<TSharedPtr<FJsonValue>>* Days = nullptr;
	if (!Root->TryGetArrayField(TEXT("days"), Days) || Days->IsEmpty())
	{
		OutError = TEXT("schedule has no days");
		return false;
	}
	// The listed day with the largest sim_day <= SimDay; a day not listed reuses the last listed one.
	TSharedPtr<FJsonObject> Chosen;
	int32 ChosenDay = -1;
	for (const TSharedPtr<FJsonValue>& Value : *Days)
	{
		const TSharedPtr<FJsonObject> Day = Value->AsObject();
		int32 Listed = 0;
		if (Day && Day->TryGetNumberField(TEXT("sim_day"), Listed) && Listed <= SimDay && Listed > ChosenDay)
		{
			Chosen = Day;
			ChosenDay = Listed;
		}
	}
	if (!Chosen)
	{
		OutError = FString::Printf(TEXT("no schedule day at or before %d"), SimDay);
		return false;
	}
	OutDayState = FDayStateMsg();
	OutDayState.SimDay = SimDay;
	const TArray<TSharedPtr<FJsonValue>>* Lesions = nullptr;
	if (Chosen->TryGetArrayField(TEXT("lesions"), Lesions))
	{
		for (const TSharedPtr<FJsonValue>& Value : *Lesions)
		{
			FLesionState Lesion;
			if (!ParseLesion(Value->AsObject(), Lesion, OutError))
			{
				return false;
			}
			OutDayState.Lesions.Add(Lesion);
		}
	}
	return true;
}

#if WITH_EDITOR
void ALesionManager::ShowScheduleDay()
{
	FDayStateMsg Day;
	FString Error;
	if (LoadScheduleDay(SchedulePath.IsEmpty() ? DefaultSchedulePath() : SchedulePath, ScheduleDay, Day, Error))
	{
		ApplyDayState(Day);
		UE_LOG(LogLesions, Display, TEXT("Showing schedule day %d: %d lesions, %d leaflets stamped"), ScheduleDay, Day.Lesions.Num(), RenderTargets.Num());
	}
	else
	{
		UE_LOG(LogLesions, Error, TEXT("Lesion schedule: %s"), *Error);
	}
}

void ALesionManager::ClearLesions()
{
	ApplyDayState(FDayStateMsg());
}
#endif
