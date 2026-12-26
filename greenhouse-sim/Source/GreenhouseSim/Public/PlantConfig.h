#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PlantConfig.generated.h"

class UMaterialInterface;
class UStaticMesh;

/**
 * Shape settings of the placeholder tomato plant (asset Core/DA_PlantConfig).
 * The class defaults are the project defaults; an ATomatoPlant without a config uses them.
 */
UCLASS(BlueprintType)
class GREENHOUSESIM_API UPlantConfig : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Leaflets per plant. LeafId = PlantId * LeafletsPerPlant + index + 1, so the level must keep ids <= 65535. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "1", ClampMax = "400"))
	int32 LeafletsPerPlant = 20;

	/** Leaflets per compound leaf: pairs along the rachis plus one terminal leaflet (5 = 2 pairs + terminal). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "1"))
	int32 LeafletsPerLeaf = 5;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "10"))
	float PlantHeightCm = 80.f;

	/** Length of a compound leaf's rachis (stem to terminal leaflet). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "1"))
	float RachisLengthCm = 14.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "0.1"))
	float StemDiameterCm = 1.2f;

	/** Leaflet size along U (petiole to tip) and V (across). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "1"))
	float LeafletLengthMm = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "1"))
	float LeafletWidthMm = 35.f;

	/** Sideways offset of a paired leaflet's base from the rachis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "0"))
	float PetioleLengthCm = 0.4f;

	/** Angle between a paired leaflet and the rachis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "0", ClampMax = "90"))
	float LeafletAngleDeg = 60.f;

	/** Leaflets of the same plant closer than this count as neighbours (disease spread). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "0"))
	float NeighbourDistanceMm = 30.f;

	/** Layout seed; each plant adds its PlantId so the plants differ. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant")
	int32 RandomSeed = 0;

	/** Empty = /Engine/BasicShapes/Cylinder. Replaced by SM_Stem_## when the real assets arrive. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Meshes")
	TSoftObjectPtr<UStaticMesh> StemMesh;

	/** Empty = /Engine/BasicShapes/BasicShapeMaterial tinted green. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Meshes")
	TSoftObjectPtr<UMaterialInterface> LeafletMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Meshes")
	TSoftObjectPtr<UMaterialInterface> StemMaterial;
};
