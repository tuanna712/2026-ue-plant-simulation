#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetCompilingManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "ShaderCompiler.h"
#include "TomatoPlant.h"

namespace GreenhouseSimTests
{
	constexpr EAutomationTestFlags TestFlags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter;

	/** AddInfo that also goes to the log, so command-line runs show measured numbers. */
	inline void Note(FAutomationTestBase& Test, const FString& Text)
	{
		Test.AddInfo(Text);
		UE_LOG(LogTemp, Display, TEXT("[%s] %s"), *Test.GetTestFullName(), *Text);
	}

	/** Finish compiling assets and shaders, so the next render uses the real materials. */
	inline void FinishCompiling()
	{
#if WITH_EDITOR
		FAssetCompilingManager::Get().FinishAllCompilation();
#endif
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}
	}

	/** A throwaway game world for one test. */
	struct FTestWorld
	{
		UWorld* World = nullptr;

		FTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);
		}

		~FTestWorld()
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}

		ATomatoPlant* SpawnPlant(int32 PlantId, const FVector& Location = FVector::ZeroVector)
		{
			ATomatoPlant* Plant = World->SpawnActor<ATomatoPlant>(Location, FRotator::ZeroRotator);
			Plant->SetPlantId(PlantId);
			return Plant;
		}
	};
}

#endif
