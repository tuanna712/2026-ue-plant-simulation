#include "GreenhouseGameMode.h"

#include "GameFramework/SpectatorPawn.h"

AGreenhouseGameMode::AGreenhouseGameMode()
{
	DefaultPawnClass = ASpectatorPawn::StaticClass();
}
