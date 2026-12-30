#pragma once

#include "CoreMinimal.h"
#include "ProtocolMessages.h"

class ATomatoPlant;
class UWorld;

/** One sampled point: ROS world frame (x forward, y left, z up), metres; labels from the scene. */
struct GREENHOUSESIM_API FCloudPoint
{
	FVector3f Position = FVector3f::ZeroVector;
	/** Front (upper) side normal of the leaflet, unit length. */
	FVector3f Normal = FVector3f::ZeroVector;
	/** Leaflet UV (u across, v along, tip at small v), as in the leaf registry and lesion states. */
	FVector2f Uv = FVector2f::ZeroVector;
	int32 PlantId = 0;
	int32 LeafId = 0;
	/** Visible lesion of the day whose disc holds the point (the nearest centre if discs overlap); 0 = healthy. */
	int32 LesionId = 0;
};

/**
 * Ground-truth point clouds of the plants for re-ID (sim-first plan B8): points on the leaflets' front surfaces,
 * labelled with plant, leaf and lesion, written as binary little-endian PLY.
 *
 * Each leaflet gets its share of a plant's points by surface area (largest remainder, so a leaflet's count is
 * within one point of NumPoints * its share), then points spread over its triangles by area. Stems, fruit and the
 * background canopy carry no leaf id and are not sampled.
 */
struct GREENHOUSESIM_API FPointCloudExporter
{
	static constexpr int32 DefaultPointsPerPlant = 50000;

	/** Points on Plant's leaflets. Same plant, NumPoints, Seed and day give the same points. DayState may be null (no lesion labels). */
	static TArray<FCloudPoint> SamplePlant(const ATomatoPlant& Plant, int32 NumPoints, int32 Seed, const FDayStateMsg* DayState = nullptr);

	/** Writes Points as binary PLY: float x y z nx ny nz u v, int plant_id leaf_id lesion_id. Comments go in the header. */
	static bool WritePly(const FString& Path, const TArray<FCloudPoint>& Points, const TArray<FString>& Comments, FString& OutError);

	/** Writes Dir/FileName(day, plant) for every plant in World with leaf ids (background plants have none and are skipped);
	 * returns the number of files written (errors in OutError). */
	static int32 ExportDay(UWorld* World, const FString& Dir, const FDayStateMsg& DayState, int32 PointsPerPlant, FString& OutError);

	/** day_<NN>_plant_<N>.ply */
	static FString FileName(int32 SimDay, int32 PlantId);

	/** Seed ExportDay uses for a plant on a day: different points each day, the same on a rerun. */
	static int32 DaySeed(int32 SimDay, int32 PlantId) { return PlantId * 1000 + SimDay; }
};
