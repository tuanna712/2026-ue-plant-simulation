#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "LeafRegistryLibrary.generated.h"

class UWorld;

/** One entry of greenhouse-edge/config/leaf_ids.json (read by world_model.LeafRegistry). */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FLeafRecord
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Plant")
	int32 LeafId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Plant")
	int32 PlantId = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Plant")
	FString Name;

	/** One side of the leaflet: the flat area of its outline. */
	UPROPERTY(BlueprintReadOnly, Category = "Plant")
	double AreaMm2 = 0.0;

	/** Millimeters per UV unit across (u) and along (v) the leaflet. */
	UPROPERTY(BlueprintReadOnly, Category = "Plant")
	double MmPerU = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "Plant")
	double MmPerV = 0.0;

	/** sqrt(MmPerU * MmPerV): one scale for both axes, kept for readers of the older format. */
	UPROPERTY(BlueprintReadOnly, Category = "Plant")
	double MmPerUv = 0.0;

	/** Leaflet outline in UV (tip at the top); leaf tissue is inside it. */
	UPROPERTY(BlueprintReadOnly, Category = "Plant")
	TArray<FVector2D> Outline;

	/** Leaf ids of the same plant within the neighbour distance. */
	UPROPERTY(BlueprintReadOnly, Category = "Plant")
	TArray<int32> Neighbours;
};

/** Collects every plant's leaflets in a level and writes the leaf registry for the edge. */
UCLASS()
class GREENHOUSESIM_API ULeafRegistryLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** All leaflets of all ATomatoPlant actors, sorted by LeafId. False (with a reason) on duplicate PlantId/LeafId or an id outside 1..65535. */
	static bool BuildLeafRegistry(const UWorld* World, TArray<FLeafRecord>& OutRecords, FString& OutError);

	static FString ToJson(const TArray<FLeafRecord>& Records);

	/** <project>/../greenhouse-edge/config/leaf_ids.json */
	UFUNCTION(BlueprintPure, Category = "Plant")
	static FString DefaultExportPath();

	/** Builds the registry and writes it to FilePath (DefaultExportPath() if empty). */
	UFUNCTION(BlueprintCallable, Category = "Plant", meta = (WorldContext = "WorldContextObject"))
	static bool ExportLeafRegistry(const UObject* WorldContextObject, const FString& FilePath, FString& OutError, int32& OutLeafCount);
};
