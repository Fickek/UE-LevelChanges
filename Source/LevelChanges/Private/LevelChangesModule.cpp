#include "LevelChangesModule.h"
#include "SLevelChangesPanel.h"

#include "Framework/Docking/TabManager.h"
#include "Widgets/Docking/SDockTab.h"
#include "ToolMenus.h"
#include "Styling/AppStyle.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"

#define LOCTEXT_NAMESPACE "FLevelChangesModule"

const FName FLevelChangesModule::TabName(TEXT("LevelChanges"));

void FLevelChangesModule::StartupModule()
{
	// Remove HEAD copies left from the previous session
	IFileManager::Get().DeleteDirectory(*(FPaths::DiffDir() / TEXT("LevelChanges")), false, true);

	FGlobalTabmanager::Get()->RegisterNomadTabSpawner(TabName,
		FOnSpawnTab::CreateRaw(this, &FLevelChangesModule::SpawnTab))
		.SetDisplayName(LOCTEXT("TabTitle", "Level Changes"))
		.SetTooltipText(LOCTEXT("TabTip", "Git changes of levels and assets with property diff"))
		.SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Diff"))
		.SetMenuType(ETabSpawnerMenuType::Hidden);

	UToolMenus::RegisterStartupCallback(FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FLevelChangesModule::RegisterMenus));
}

void FLevelChangesModule::ShutdownModule()
{
	UToolMenus::UnRegisterStartupCallback(this);
	UToolMenus::UnregisterOwner(this);
	FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(TabName);
}

void FLevelChangesModule::RegisterMenus()
{
	FToolMenuOwnerScoped OwnerScoped(this);

	auto OpenTab = FUIAction(FExecuteAction::CreateLambda([]()
	{
		FGlobalTabmanager::Get()->TryInvokeTab(FLevelChangesModule::TabName);
	}));

	// Window menu
	if (UToolMenu* Menu = UToolMenus::Get()->ExtendMenu("LevelEditor.MainMenu.Window"))
	{
		FToolMenuSection& Section = Menu->FindOrAddSection("LevelChanges", LOCTEXT("Section", "Level Changes"));
		Section.AddMenuEntry("OpenLevelChanges",
			LOCTEXT("MenuEntry", "Level Changes"),
			LOCTEXT("MenuTip", "Open Level Changes"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Diff"),
			OpenTab);
	}

	// Toolbar button
	if (UToolMenu* Toolbar = UToolMenus::Get()->ExtendMenu("LevelEditor.LevelEditorToolBar.User"))
	{
		FToolMenuSection& Section = Toolbar->FindOrAddSection("LevelChanges");
		Section.AddEntry(FToolMenuEntry::InitToolBarButton("OpenLevelChangesButton",
			OpenTab,
			LOCTEXT("ButtonLabel", "Changes"),
			LOCTEXT("ButtonTip", "Open Level Changes"),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "SourceControl.Actions.Diff")));
	}
}

TSharedRef<SDockTab> FLevelChangesModule::SpawnTab(const FSpawnTabArgs& Args)
{
	return SNew(SDockTab)
		.TabRole(ETabRole::NomadTab)
		[
			SNew(SLevelChangesPanel)
		];
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FLevelChangesModule, LevelChanges)
