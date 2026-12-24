#include "SimTestWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GreenhouseGameMode.h"
#include "SimDebugHUD.h"

using namespace GreenhouseSimTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSimDebugHUDTest, "GreenhouseSim.Bridge.DebugOverlay", TestFlags)
bool FSimDebugHUDTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("the project game mode uses the overlay"), GetDefault<AGreenhouseGameMode>()->HUDClass.Get(), ASimDebugHUD::StaticClass());

	TestEqual(TEXT("848 px image on a 1280 px screen: half the width"), ASimDebugHUD::FitScale(848, 1280), 640.0 / 848);
	TestEqual(TEXT("never enlarged"), ASimDebugHUD::FitScale(848, 4000), 1.0);
	TestEqual(TEXT("no image"), ASimDebugHUD::FitScale(0, 1280), 1.0);

	const FBox2D R = ASimDebugHUD::ImageBoxToScreen(FVector4(100, 50, 140, 90), FVector2D(16, 16), 0.5);
	TestEqual(TEXT("min"), R.Min, FVector2D(66, 41));
	TestEqual(TEXT("max"), R.Max, FVector2D(86, 61));
	return true;
}

#endif
