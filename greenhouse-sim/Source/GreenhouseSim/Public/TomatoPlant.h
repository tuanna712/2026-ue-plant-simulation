#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "TomatoPlant.generated.h"

class UPlantConfig;
class UPlantIdentityComponent;
class UProceduralMeshComponent;
class UPrimitiveComponent;
class UStaticMeshComponent;
struct FLeafRecord;

/**
 * Placeholder tomato plant: a stem and compound leaves (a rachis with leaflet pairs and a terminal leaflet) placed
 * 137.5 degrees apart up the stem. Leaflets are procedural (curved, two-sided, UV 0..1 each) and get a LeafId
 * through UPlantIdentityComponent; leaflet index = compound leaf * LeafletsPerLeaf + position on the leaf.
 * Swap to the real assets later through UPlantConfig.
 */
UCLASS()
class GREENHOUSESIM_API ATomatoPlant : public AActor
{
	GENERATED_BODY()

public:
	ATomatoPlant();

	virtual void OnConstruction(const FTransform& Transform) override;

	/** Empty = UPlantConfig class defaults. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<UPlantConfig> Config;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<USceneComponent> Root;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<UStaticMeshComponent> Stem;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<UPlantIdentityComponent> Identity;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Plant")
	TArray<TObjectPtr<UProceduralMeshComponent>> Leaflets;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Plant")
	TArray<TObjectPtr<UStaticMeshComponent>> Rachises;

	UFUNCTION(BlueprintCallable, Category = "Plant")
	int32 GetPlantId() const;

	/** Sets the id and rebuilds the leaflets (new LeafIds). */
	UFUNCTION(BlueprintCallable, Category = "Plant")
	void SetPlantId(int32 NewPlantId);

	UFUNCTION(BlueprintCallable, Category = "Plant")
	void RebuildPlant();

	const UPlantConfig& GetConfig() const;

	/** Registry entries of this plant's leaflets, in world space as placed now. */
	void DescribeLeaflets(TArray<FLeafRecord>& OutRecords) const;

	/** Leaflet component of this plant with that LeafId, or null. */
	UPrimitiveComponent* FindLeaflet(int32 LeafId) const;

	/** World point (cm) and front normal on leaflet LeafId at UV (U along the length, V across). False if not this plant's leaflet. */
	bool LeafletWorldPoint(int32 LeafId, const FVector2D& Uv, FVector& OutPoint, FVector* OutNormal = nullptr) const;

	/** Leaflet length (along U) and width (along V) in mm. */
	FVector2D LeafletSizeMm() const;

	/** Point (cm) on the leaflet surface at UV in component space; the formula the mesh is built from. */
	static FVector LeafletLocalPoint(const UPlantConfig& InConfig, double U, double V, FVector* OutNormal = nullptr);

	/** Leaflet grid in component space (cm): front-face vertices and triangles, shared by all leaflets. */
	static void BuildLeafletGrid(const UPlantConfig& InConfig, TArray<FVector>& OutVertices, TArray<FVector>& OutNormals,
		TArray<FVector2D>& OutUVs, TArray<int32>& OutTriangles);

#if WITH_EDITOR
	/** Writes greenhouse-edge/config/leaf_ids.json for every plant in this level. */
	UFUNCTION(CallInEditor, Category = "Plant")
	void ExportLeafRegistry();
#endif

private:
	void ClearLeaflets();
};
