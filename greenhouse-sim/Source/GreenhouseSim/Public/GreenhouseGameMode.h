#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GreenhouseGameMode.generated.h"

/**
 * Project game mode (Config/DefaultEngine.ini GlobalDefaultGameMode). Its pawn is a spectator: no mesh,
 * so nothing extra shows up in the camera rig's frames (the engine's DefaultPawn is a sphere at the
 * origin), and Play still lets you fly around the row. The HUD is the SimBridge debug overlay (ASimDebugHUD).
 */
UCLASS()
class GREENHOUSESIM_API AGreenhouseGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AGreenhouseGameMode();
};
