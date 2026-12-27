#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "PlantConfig.generated.h"

class UMaterialInterface;
class UStaticMesh;

/** One leaflet outline from greenhouse-edge/tools/make_leaflet_textures.py (leaflets.json); see FLeafletShape. */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FLeafletOutline
{
	GENERATED_BODY()

	/** UV polygon (Unreal convention, tip at the top), positive shoelace area. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leaflet")
	TArray<FVector2D> Outline;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leaflet")
	FVector2D TipUv = FVector2D(0.5, 0.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leaflet")
	FVector2D BaseUv = FVector2D(0.5, 1.0);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leaflet")
	double Margin = 1.0 / 64.0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leaflet")
	double WidthToLength = 0.55;

	/** Material with this outline's textures (MI_Leaf_##, from make_plant_assets.py). Empty = UPlantConfig::LeafletMaterial. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leaflet")
	TSoftObjectPtr<UMaterialInterface> Material;
};

/**
 * Shape of the procedural greenhouse tomato (asset Core/DA_PlantConfig): an indeterminate plant on a string with a
 * tapering zigzag stem, compound leaves on a spiral (petiole, drooping rachis, leaflet pairs, a terminal leaflet and
 * small intercalary leaflets) and a fruit truss every few leaves. Starting values from the realistic-plant plan
 * (section 3.3). The class defaults are the project defaults; an ATomatoPlant without a config uses them.
 */
UCLASS(BlueprintType)
class GREENHOUSESIM_API UPlantConfig : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** Compound leaves on the plant (old ones are removed below the lowest). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "1", ClampMax = "40"))
	int32 LeafCount = 19;

	/** Height of the lowest leaf above the ground. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "0"))
	float FirstLeafHeightCm = 20.f;

	/** Stem length between two leaves. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "1"))
	float InternodeCm = 8.f;

	/** Stem above the top leaf (the growing head). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "0"))
	float ApexCm = 6.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "0.1"))
	float StemDiameterBaseCm = 1.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "0.1"))
	float StemDiameterTopCm = 0.6f;

	/** Sideways step of the stem at each node (the sympodial zigzag). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "0"))
	float StemZigzagCm = 0.6f;

	/** Yaw between successive leaves. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant")
	float PhyllotaxisDeg = 137.5f;

	/** Length of a mature compound leaf (petiole and rachis). Young leaves at the head are shorter. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf", meta = (ClampMin = "1"))
	float LeafLengthCm = 50.f;

	/** Size of the youngest (top) leaf relative to a mature one. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf", meta = (ClampMin = "0.05", ClampMax = "1"))
	float YoungLeafScale = 0.35f;

	/** Part of the leaf length before the first leaflet pair. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf", meta = (ClampMin = "0", ClampMax = "0.5"))
	float PetioleFraction = 0.15f;

	/** Leaflet pairs per leaf, picked per leaf in this range. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf", meta = (ClampMin = "1"))
	int32 LeafletPairsMin = 4;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf", meta = (ClampMin = "1"))
	int32 LeafletPairsMax = 5;

	/** Chance of a pair of small intercalary leaflets in each gap between leaflet pairs. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf", meta = (ClampMin = "0", ClampMax = "1"))
	float IntercalaryChance = 0.7f;

	/** Angle of a leaf above horizontal where it leaves the stem: young (top) and old (bottom) leaves. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf")
	float LeafRiseYoungDeg = 55.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf")
	float LeafRiseOldDeg = 25.f;

	/** How far the rachis bends down from its base to its tip: young and old leaves. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf")
	float RachisDroopYoungDeg = 25.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf")
	float RachisDroopOldDeg = 60.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaf", meta = (ClampMin = "0.05"))
	float RachisDiameterCm = 0.45f;

	/** Terminal leaflet of a mature leaf; lateral leaflets grow from 70 % (nearest the stem) to 100 % of it.
	 * Greenhouse leaves are leafy: the leaflets hide most of the rachis (B1b.9, reference photo). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "5"))
	float TerminalLeafletLengthMm = 160.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "0.05", ClampMax = "1"))
	float IntercalaryScale = 0.3f;

	/** Angle between a lateral leaflet and the rachis. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "0", ClampMax = "90"))
	float LeafletAngleDeg = 60.f;

	/** Leaflet stalk (petiolule) length of a mature leaflet. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "0"))
	float PetioluleLengthMm = 10.f;

	/** Leaflets of the same plant closer than this count as neighbours (disease spread). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Leaflet", meta = (ClampMin = "0"))
	float NeighbourDistanceMm = 30.f;

	/** A fruit truss after every this many leaves (0 = none). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fruit", meta = (ClampMin = "0"))
	int32 TrussEveryLeaves = 3;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fruit", meta = (ClampMin = "0"))
	int32 FruitsPerTrussMin = 4;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fruit", meta = (ClampMin = "0"))
	int32 FruitsPerTrussMax = 7;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Fruit", meta = (ClampMin = "0.1"))
	float FruitDiameterCm = 6.5f;

	/** Layout seed; each plant adds its PlantId so the plants differ. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant")
	int32 RandomSeed = 0;

	/** Leaflet outlines and their materials (make_plant_assets.py copies them from leaflets.json). Empty = built-in generated outlines. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Leaflet")
	TArray<FLeafletOutline> LeafletOutlines;

	/** Empty = /Engine/BasicShapes/BasicShapeMaterial tinted green. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Materials")
	TSoftObjectPtr<UMaterialInterface> LeafletMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Materials")
	TSoftObjectPtr<UMaterialInterface> StemMaterial;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Materials")
	TSoftObjectPtr<UMaterialInterface> FruitMaterial;

	double StemHeightCm() const { return FirstLeafHeightCm + (LeafCount - 1) * InternodeCm + ApexCm; }
};
