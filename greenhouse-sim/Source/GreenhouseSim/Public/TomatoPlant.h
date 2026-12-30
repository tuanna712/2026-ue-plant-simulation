#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "LeafletMesh.h"
#include "TomatoPlant.generated.h"

class UPlantConfig;
class UPlantIdentityComponent;
class UProceduralMeshComponent;
class UPrimitiveComponent;
class UStaticMeshComponent;
struct FLeafRecord;

/** How one leaflet was made: enough to rebuild its mesh (FLeafletMesh) without re-running the layout. */
USTRUCT()
struct GREENHOUSESIM_API FLeafletPlacement
{
	GENERATED_BODY()

	/** 0 lateral, 1 terminal, 2 intercalary. */
	UPROPERTY()
	int32 Kind = 0;

	/** Compound leaf the leaflet sits on, 0 = lowest (oldest). */
	UPROPERTY()
	int32 LeafIndex = 0;

	/** Index into the plant's outlines (UPlantConfig::LeafletOutlines, or the generated ones). */
	UPROPERTY()
	int32 OutlineIndex = 0;

	UPROPERTY()
	float LengthMm = 60.f;

	UPROPERTY()
	float MidribFoldDeg = 0.f;

	UPROPERTY()
	float ArchMm = 0.f;

	UPROPERTY()
	float TipDroopMm = 0.f;

	UPROPERTY()
	float EdgeWaveMm = 0.f;

	UPROPERTY()
	float EdgeWaves = 0.f;

	UPROPERTY()
	float TwistDeg = 0.f;

	UPROPERTY()
	int32 Seed = 0;

	FLeafletBend Bend() const { return FLeafletBend{MidribFoldDeg, ArchMm, TipDroopMm, EdgeWaveMm, EdgeWaves, TwistDeg}; }
};

/**
 * Procedural greenhouse tomato (see UPlantConfig): a tapering zigzag stem, compound leaves on a spiral (petiole,
 * drooping rachis, lateral leaflet pairs, small intercalary leaflets, a terminal leaflet), a fruit truss every few
 * leaves and a support string. Stem, rachises and leaflet stalks are tubes in one procedural mesh (Stem). Each
 * leaflet is its own two-sided procedural mesh built by FLeafletMesh from an outline, with UVs from the outline,
 * and gets a LeafId through UPlantIdentityComponent (leaflet index in build order, stride MaxLeafletsPerPlant).
 * Lower leaves are older: larger, flatter and drooping more. Same PlantId and seed, same plant.
 */
UCLASS()
class GREENHOUSESIM_API ATomatoPlant : public AActor
{
	GENERATED_BODY()

public:
	ATomatoPlant();

	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void PostLoad() override;
	virtual void PostDuplicate(bool bDuplicateForPIE) override;
	virtual void PostRegisterAllComponents() override;

	/** Empty = UPlantConfig class defaults. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<UPlantConfig> Config;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<USceneComponent> Root;

	/** Stem, rachises and leaflet stalks (tubes). Blocks traces; not a leaflet, so it has no LeafId.
	 * Like every generated component (Leaflets, Parts, Canopy) it is transient: the level saves only the plant's
	 * settings and the geometry is rebuilt on load (saved geometry made L_GreenhouseRow 2.6 GB). */
	UPROPERTY(VisibleInstanceOnly, Transient, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<UProceduralMeshComponent> Stem;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<UPlantIdentityComponent> Identity;

	UPROPERTY(VisibleInstanceOnly, Transient, BlueprintReadOnly, Category = "Plant")
	TArray<TObjectPtr<UProceduralMeshComponent>> Leaflets;

	/** Fruits and the support string. */
	UPROPERTY(VisibleInstanceOnly, Transient, BlueprintReadOnly, Category = "Plant")
	TArray<TObjectPtr<UStaticMeshComponent>> Parts;

	/** One per leaflet, in the order of Leaflets. */
	UPROPERTY(Transient)
	TArray<FLeafletPlacement> Placements;

	/** Background plant (greenhouse surroundings, B1b.8): no leaf ids, no custom depth, not in the leaf registry or
	 * the lesion manager. It blocks visibility traces only, so it hides id leaflets from the ground truth as it does
	 * on screen. All leaflets are merged into one coarse mesh (Canopy), one section per outline. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant")
	bool bBackground = false;

	/** All leaflets of a background plant. Null on an id plant. */
	UPROPERTY(VisibleInstanceOnly, Transient, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<UProceduralMeshComponent> Canopy;

	/** Per-run variation (AGreenhouseScene): rachis droop is scaled by DroopScale; ShadeOffset is added to every
	 * leaflet's brightness and YouthOffset to its youth. 1, 0, 0 = as configured. Applied on the next rebuild. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plant|Variation", meta = (ClampMin = "0.2", ClampMax = "3"))
	float DroopScale = 1.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plant|Variation", meta = (ClampMin = "-0.5", ClampMax = "0.5"))
	float ShadeOffset = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Plant|Variation", meta = (ClampMin = "-1", ClampMax = "1"))
	float YouthOffset = 0.f;

	/** Outline points a background leaflet keeps (about 40 triangles a side instead of about 400). */
	static constexpr int32 BackgroundOutlinePoints = 16;
	/** Background leaflets: spacing of the vertices between midrib and edge (leaflets with ids: 8 mm). */
	static constexpr double BackgroundSpacingMm = 30.0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Plant")
	int32 NumLeaves = 0;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Plant")
	int32 NumFruits = 0;

	UFUNCTION(BlueprintCallable, Category = "Plant")
	int32 GetPlantId() const;

	/** Sets the id and rebuilds the plant (new LeafIds and layout). */
	UFUNCTION(BlueprintCallable, Category = "Plant")
	void SetPlantId(int32 NewPlantId);

	UFUNCTION(BlueprintCallable, Category = "Plant")
	void RebuildPlant();

	/** Re-applies ShadeOffset and YouthOffset to the leaflets as built, without moving any geometry. */
	UFUNCTION(BlueprintCallable, Category = "Plant")
	void ApplyShade();

	const UPlantConfig& GetConfig() const;

	/** Registry entries of this plant's leaflets, in world space as placed now. */
	void DescribeLeaflets(TArray<FLeafRecord>& OutRecords) const;

	/** Leaflet component of this plant with that LeafId, or null. */
	UPrimitiveComponent* FindLeaflet(int32 LeafId) const;

	/** Position of LeafId in Leaflets and Placements, or INDEX_NONE. */
	int32 LeafletIndex(int32 LeafId) const;

	/** World point (cm) and front normal on leaflet LeafId at UV (u across, v along, tip at small v).
	 * False if it is not this plant's leaflet or the UV is outside the leaflet's outline. */
	bool LeafletWorldPoint(int32 LeafId, const FVector2D& Uv, FVector& OutPoint, FVector* OutNormal = nullptr) const;

	/** Millimeters per UV unit across (X, u) and along (Y, v) leaflet LeafId; zero if not this plant's. */
	FVector2D LeafletMmPerUv(int32 LeafId) const;

	/** Mesh of leaflet Index (its local frame, cm), rebuilt from its placement on first use; null if out of range. */
	const FLeafletMeshData* LeafletMesh(int32 Index) const;

	/** Outline OutlineIndex (wrapped) at length LengthMm. */
	FLeafletShape LeafletShape(int32 OutlineIndex, double LengthMm) const;

	/** Outlines to pick from: the config's, or GeneratedOutlines built-in ones. */
	int32 NumOutlines() const;

	static constexpr int32 GeneratedOutlines = 8;

	/** Custom primitive data slots of a leaflet, read by M_Leaf: brightness offset (0 = as textured) and youth (0..1). */
	static constexpr int32 LeafletBrightnessData = 0;
	static constexpr int32 LeafletYouthData = 1;

#if WITH_EDITOR
	/** Writes greenhouse-edge/config/leaf_ids.json for every plant in this level. */
	UFUNCTION(CallInEditor, Category = "Plant")
	void ExportLeafRegistry();
#endif

private:
	void ClearParts();
	void ShadeLeaflet(UPrimitiveComponent* Leaflet, const FLeafletPlacement& Placement) const;

	/** Set by PostLoad and PostDuplicate: the generated components were not saved (or copied), so the next
	 * PostRegisterAllComponents rebuilds them. A spawned plant is built by OnConstruction instead. */
	bool bRebuildOnRegister = false;

	/** Leaflet meshes, rebuilt from Placements on demand (not saved). */
	mutable TArray<TSharedPtr<FLeafletMeshData>> MeshCache;
};
