#include "GreenhouseGameMode.h"

#include "GameFramework/SpectatorPawn.h"
#include "SimDebugHUD.h"

AGreenhouseGameMode::AGreenhouseGameMode()
{
	DefaultPawnClass = ASpectatorPawn::StaticClass();
	HUDClass = ASimDebugHUD::StaticClass();
}
