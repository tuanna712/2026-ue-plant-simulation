#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "PlantIdentityComponent.generated.h"

class UPrimitiveComponent;

/** One leaflet of a plant and its id (the value in the stencil image; Custom Stencil holds one byte of it at a time). */
USTRUCT(BlueprintType)
struct GREENHOUSESIM_API FLeafletInfo
{
	GENERATED_BODY()

	/** 1..65535; 0 means "not a leaflet" in the stencil image. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	int32 LeafId = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	FString Name;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Plant")
	TObjectPtr<UPrimitiveComponent> Component = nullptr;
};

/**
 * Gives a plant its PlantId and each leaflet a LeafId. Custom Stencil is 8 bit, so a leaflet's Custom Stencil value
 * holds the id's low byte; ASimCameraRig switches every plant to the high byte for a second stencil pass
 * (SetStencilByteInWorld) and back, and combines the two images into 16-bit ids.
 * LeafId = PlantId * MaxLeafletsPerPlant + index + 1 (stable across reloads).
 */
UCLASS(ClassGroup = (Greenhouse), meta = (BlueprintSpawnableComponent))
class GREENHOUSESIM_API UPlantIdentityComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxLeafId = 65535;

	/** Leaf id stride between plants: LeafId = PlantId * MaxLeafletsPerPlant + index + 1, so 163 plants fit in 16 bits. */
	static constexpr int32 MaxLeafletsPerPlant = 400;

	UPlantIdentityComponent();

	/** 0..N-1, unique in the level. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Plant", meta = (ClampMin = "0"))
	int32 PlantId = 0;

	/** Filled by ATomatoPlant::RebuildPlant; not saved (the leaflets are rebuilt on load). */
	UPROPERTY(VisibleAnywhere, Transient, BlueprintReadOnly, Category = "Plant")
	TArray<FLeafletInfo> Leaflets;

	/** Assigns ids in array order and turns on Custom Depth with the id's low byte as stencil. Ids outside 1..MaxLeafId get stencil 0 and an error. */
	void AssignLeafIds(const TArray<UPrimitiveComponent*>& InLeaflets, const TArray<FString>& Names, int32 LeafletsPerPlant);

	/** 0 if the component is not one of this plant's leaflets. */
	UFUNCTION(BlueprintCallable, Category = "Plant")
	int32 FindLeafId(const UPrimitiveComponent* Component) const;

	/** Byte 0 (low) or 1 (high) of a leaf id as a Custom Stencil value; 0 for an id outside 1..MaxLeafId. */
	static int32 StencilByte(int32 LeafId, int32 Byte)
	{
		return LeafId >= 1 && LeafId <= MaxLeafId ? (LeafId >> (8 * Byte)) & 0xFF : 0;
	}

	/** Sets every leaflet's Custom Stencil value to byte 0 (low, the resting state) or 1 (high) of its id. Cheap:
	 * the proxy gets the value through a render command, in order with later scene captures. */
	void SetStencilByte(int32 Byte);

	/** SetStencilByte on every plant in World. Returns the largest leaf id there (0 if none). */
	static int32 SetStencilByteInWorld(const UWorld* World, int32 Byte);

	/** Largest leaf id of any plant in World (0 if none). */
	static int32 MaxLeafIdInWorld(const UWorld* World);

	static int32 LeafIdFor(int32 PlantId, int32 Index, int32 LeafletsPerPlant)
	{
		return PlantId * LeafletsPerPlant + Index + 1;
	}
};
