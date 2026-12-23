#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PlantIdentityComponent.generated.h"

class UPrimitiveComponent;

/** One leaflet of a plant and its id (= Custom Stencil value). */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FLeafletInfo
{
	GENERATED_BODY()

	/** 1..255; 0 means "not a leaflet" in the stencil buffer. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	int32 LeafId = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	FString Name;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<UPrimitiveComponent> Component = nullptr;
};

/**
 * Gives a plant its PlantId and each leaflet a LeafId, written into the leaflet's Custom Stencil value.
 * LeafId = PlantId * LeafletsPerPlant + index + 1 (stable across reloads and the same as the placeholder registry).
 */
UCLASS(ClassGroup = (Greenhouse), meta = (BlueprintSpawnableComponent))
class GREENHOUSESIM_API UPlantIdentityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxLeafId = 255;

	UPlantIdentityComponent();

	/** 0..N-1, unique in the level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "0"))
	int32 PlantId = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	TArray<FLeafletInfo> Leaflets;

	/** Assigns ids in array order and turns on Custom Depth with the id as stencil. Ids above 255 get stencil 0 and an error. */
	void AssignLeafIds(const TArray<UPrimitiveComponent*>& InLeaflets, const TArray<FString>& Names, int32 LeafletsPerPlant);

	/** 0 if the component is not one of this plant's leaflets. */
	UFUNCTION(BlueprintCallable, Category = "Plant")
	int32 FindLeafId(const UPrimitiveComponent* Component) const;

	static int32 LeafIdFor(int32 PlantId, int32 Index, int32 LeafletsPerPlant)
	{
		return PlantId * LeafletsPerPlant + Index + 1;
	}
};
