#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class FLevelChangesModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

	static const FName TabName;

private:
	void RegisterMenus();
	TSharedRef<class SDockTab> SpawnTab(const class FSpawnTabArgs& Args);
};
