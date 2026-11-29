#include "SLevelChangesPanel.h"
#include "LevelChangesGit.h"
#include "LevelChangesDiff.h"

#include "Editor.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "IAssetTools.h"
#include "IAssetTypeActions.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "WorldPartition/WorldPartitionActorDesc.h"
#include "WorldPartition/WorldPartitionActorDescUtils.h"
#include "Misc/Paths.h"

#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"
#include "Widgets/Layout/SSplitter.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"

#define LOCTEXT_NAMESPACE "LevelChanges"

namespace LevelChangesColumns
{
	static const FName ColCheck(TEXT("Check"));
	static const FName ColStatus(TEXT("Status"));
	static const FName ColStaged(TEXT("Staged"));
	static const FName ColName(TEXT("Name"));
	static const FName ColClass(TEXT("Class"));
	static const FName ColFile(TEXT("File"));

	static const FName ColProperty(TEXT("Property"));
	static const FName ColOld(TEXT("Old"));
	static const FName ColNew(TEXT("New"));
}

// ============================================================
// Rows
// ============================================================

class SChangeRow : public SMultiColumnTableRow<TSharedPtr<FChangeEntry>>
{
public:
	SLATE_BEGIN_ARGS(SChangeRow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner, TSharedPtr<FChangeEntry> InItem)
	{
		Item = InItem;
		SMultiColumnTableRow<TSharedPtr<FChangeEntry>>::Construct(FSuperRowType::FArguments(), Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		TSharedPtr<FChangeEntry> E = Item;

		if (Column == LevelChangesColumns::ColCheck)
		{
			return SNew(SCheckBox)
				.IsChecked_Lambda([E]() { return E->bChecked ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
				.OnCheckStateChanged_Lambda([E](ECheckBoxState S) { E->bChecked = (S == ECheckBoxState::Checked); });
		}
		if (Column == LevelChangesColumns::ColStatus)
		{
			return SNew(STextBlock)
				.Text(FText::FromString(LevelChangesUtils::StatusToString(E->Status)))
				.ColorAndOpacity(FSlateColor(LevelChangesUtils::StatusColor(E->Status)));
		}
		if (Column == LevelChangesColumns::ColStaged)
		{
			return SNew(STextBlock)
				.Text(FText::FromString(E->bPartlyStaged ? TEXT("partly") : (E->bStaged ? TEXT("staged") : TEXT(""))))
				.ToolTipText(FText::FromString(E->bPartlyStaged ? TEXT("Staged, but changed again after staging - stage it again to include the latest changes") : TEXT("")))
				.ColorAndOpacity(FSlateColor(FLinearColor(0.4f, 0.8f, 1.0f)));
		}
		if (Column == LevelChangesColumns::ColName)
		{
			return SNew(STextBlock).Text(FText::FromString(E->Label));
		}
		if (Column == LevelChangesColumns::ColClass)
		{
			return SNew(STextBlock).Text(FText::FromString(E->ClassName))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground());
		}
		if (Column == LevelChangesColumns::ColFile)
		{
			return SNew(STextBlock).Text(FText::FromString(E->ProjectPath))
				.ToolTipText(FText::FromString(E->ProjectPath))
				.ColorAndOpacity(FSlateColor::UseSubduedForeground());
		}
		return SNullWidget::NullWidget;
	}

private:
	TSharedPtr<FChangeEntry> Item;
};

class SDiffRow : public SMultiColumnTableRow<TSharedPtr<FPropertyChange>>
{
public:
	SLATE_BEGIN_ARGS(SDiffRow) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& Owner, TSharedPtr<FPropertyChange> InItem)
	{
		Item = InItem;
		SMultiColumnTableRow<TSharedPtr<FPropertyChange>>::Construct(FSuperRowType::FArguments(), Owner);
	}

	virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& Column) override
	{
		if (Column == LevelChangesColumns::ColProperty)
		{
			return SNew(STextBlock).Text(FText::FromString(Item->Property));
		}
		if (Column == LevelChangesColumns::ColOld)
		{
			return SNew(STextBlock).Text(FText::FromString(Item->OldValue))
				.ToolTipText(FText::FromString(Item->OldValue))
				.ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.55f, 0.55f)));
		}
		if (Column == LevelChangesColumns::ColNew)
		{
			return SNew(STextBlock).Text(FText::FromString(Item->NewValue))
				.ToolTipText(FText::FromString(Item->NewValue))
				.ColorAndOpacity(FSlateColor(FLinearColor(0.55f, 1.0f, 0.55f)));
		}
		return SNullWidget::NullWidget;
	}

private:
	TSharedPtr<FPropertyChange> Item;
};

// ============================================================
// Construct
// ============================================================

static TSharedRef<SWidget> MakeToggle(const FText& Label, bool* Value, TFunction<void()> OnChanged)
{
	return SNew(SCheckBox)
		.IsChecked_Lambda([Value]() { return *Value ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
		.OnCheckStateChanged_Lambda([Value, OnChanged](ECheckBoxState S) { *Value = (S == ECheckBoxState::Checked); OnChanged(); })
		[
			SNew(STextBlock).Text(Label)
		];
}

void SLevelChangesPanel::Construct(const FArguments& InArgs)
{
	auto Reapply = [this]() { ApplyFilter(); };

	ChildSlot
	[
		SNew(SVerticalBox)

		// ---------- Toolbar ----------
		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 6, 0)
			[
				SNew(SButton).Text(LOCTEXT("Refresh", "Refresh"))
				.ToolTipText(LOCTEXT("RefreshTip", "Re-read git status. Save the level first - unsaved changes are not on disk."))
				.OnClicked(this, &SLevelChangesPanel::OnRefreshClicked)
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(0, 0, 8, 0)
			[
				SNew(SSearchBox)
				.HintText(LOCTEXT("Search", "Search by name, class or path..."))
				.OnTextChanged_Lambda([this](const FText& T) { FilterText = T.ToString(); ApplyFilter(); })
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)
			[ MakeToggle(LOCTEXT("CurMap", "Current map only"), &bOnlyCurrentMap, Reapply) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)
			[ MakeToggle(LOCTEXT("LevelOnly", "Actors only"), &bShowLevelOnly, Reapply) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)
			[ MakeToggle(LOCTEXT("Mod", "Modified"), &bShowModified, Reapply) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)
			[ MakeToggle(LOCTEXT("Add", "Added"), &bShowAdded, Reapply) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(4, 0)
			[ MakeToggle(LOCTEXT("Del", "Deleted"), &bShowDeleted, Reapply) ]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(12, 0, 4, 0)
			[
				SNew(SBox).ToolTipText(LOCTEXT("EdOnlyTip", "Skip editor-only and transient components (billboards, arrows, sprites) in the property diff. They exist on the live actor but not on the HEAD copy, so they show up as false 'added' components."))
				[
					MakeToggle(LOCTEXT("EdOnly", "Hide editor-only comps"), &bHideEditorOnlyComponents, [this]() { SelectEntry(Selected); })
				]
			]
		]

		// ---------- Main split ----------
		+ SVerticalBox::Slot().FillHeight(1.0f).Padding(4)
		[
			SNew(SSplitter).Orientation(Orient_Horizontal)

			+ SSplitter::Slot().Value(0.55f)
			[
				SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
				[
					SAssignNew(ChangeList, SListView<TSharedPtr<FChangeEntry>>)
					.ListItemsSource(&FilteredEntries)
					.SelectionMode(ESelectionMode::Single)
					.OnGenerateRow(this, &SLevelChangesPanel::OnGenerateChangeRow)
					.OnSelectionChanged(this, &SLevelChangesPanel::OnSelectionChanged)
					.OnMouseButtonDoubleClick(this, &SLevelChangesPanel::OnRowDoubleClick)
					.HeaderRow
					(
						SNew(SHeaderRow)
						+ SHeaderRow::Column(LevelChangesColumns::ColCheck).FixedWidth(26).DefaultLabel(FText::GetEmpty())
						+ SHeaderRow::Column(LevelChangesColumns::ColStatus).FixedWidth(70).DefaultLabel(LOCTEXT("ColStatus", "Status"))
						+ SHeaderRow::Column(LevelChangesColumns::ColStaged).FixedWidth(55).DefaultLabel(LOCTEXT("ColStaged", "Index"))
						+ SHeaderRow::Column(LevelChangesColumns::ColName).FillWidth(0.3f).DefaultLabel(LOCTEXT("ColName", "Name"))
						+ SHeaderRow::Column(LevelChangesColumns::ColClass).FillWidth(0.2f).DefaultLabel(LOCTEXT("ColClass", "Class"))
						+ SHeaderRow::Column(LevelChangesColumns::ColFile).FillWidth(0.5f).DefaultLabel(LOCTEXT("ColFile", "File"))
					)
				]
			]

			+ SSplitter::Slot().Value(0.45f)
			[
				SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight().Padding(4)
					[
						SAssignNew(DetailHeader, STextBlock)
						.Font(FAppStyle::GetFontStyle("BoldFont"))
						.AutoWrapText(true)
						.Text(LOCTEXT("SelectHint", "Select a change to see what exactly changed"))
					]
					+ SVerticalBox::Slot().AutoHeight().Padding(4)
					[
						SNew(SHorizontalBox)
						+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
						[
							SNew(SButton).Text(LOCTEXT("Focus", "Focus in level"))
							.IsEnabled_Lambda([this]() { return Selected.IsValid() && Selected->Kind == EChangeKind::Actor && Selected->Status != EChangeStatus::Deleted; })
							.OnClicked(this, &SLevelChangesPanel::OnFocusClicked)
						]
						+ SHorizontalBox::Slot().AutoWidth()
						[
							SNew(SButton).Text(LOCTEXT("Diff", "Open visual diff (vs HEAD)"))
							.ToolTipText(LOCTEXT("DiffTip", "Opens the built-in UE diff tool - Blueprint graphs, DataAssets, etc."))
							.IsEnabled_Lambda([this]() { return Selected.IsValid() && Selected->Kind == EChangeKind::Asset && Selected->Status == EChangeStatus::Modified; })
							.OnClicked(this, &SLevelChangesPanel::OnOpenDiffClicked)
						]
					]
					+ SVerticalBox::Slot().FillHeight(1.0f).Padding(4)
					[
						SAssignNew(DiffList, SListView<TSharedPtr<FPropertyChange>>)
						.ListItemsSource(&Diffs)
						.SelectionMode(ESelectionMode::Single)
						.OnGenerateRow(this, &SLevelChangesPanel::OnGenerateDiffRow)
						.HeaderRow
						(
							SNew(SHeaderRow)
							+ SHeaderRow::Column(LevelChangesColumns::ColProperty).FillWidth(0.34f).DefaultLabel(LOCTEXT("ColProp", "Property"))
							+ SHeaderRow::Column(LevelChangesColumns::ColOld).FillWidth(0.33f).DefaultLabel(LOCTEXT("ColOld", "Was (HEAD)"))
							+ SHeaderRow::Column(LevelChangesColumns::ColNew).FillWidth(0.33f).DefaultLabel(LOCTEXT("ColNew", "Now"))
						)
					]
				]
			]
		]

		// ---------- Commit area ----------
		+ SVerticalBox::Slot().AutoHeight().Padding(4)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0).VAlign(VAlign_Top)
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 2)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
					[ SNew(SButton).Text(LOCTEXT("CheckAll", "Check all")).OnClicked(this, &SLevelChangesPanel::OnCheckAllClicked, true) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[ SNew(SButton).Text(LOCTEXT("UncheckAll", "Uncheck all")).OnClicked(this, &SLevelChangesPanel::OnCheckAllClicked, false) ]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0, 0, 4, 0)
					[ SNew(SButton).Text(LOCTEXT("Stage", "Stage checked")).OnClicked(this, &SLevelChangesPanel::OnStageClicked) ]
					+ SHorizontalBox::Slot().AutoWidth()
					[ SNew(SButton).Text(LOCTEXT("Unstage", "Unstage checked")).OnClicked(this, &SLevelChangesPanel::OnUnstageClicked) ]
				]
			]
			+ SHorizontalBox::Slot().FillWidth(1.0f).Padding(4, 0)
			[
				SNew(SBox).HeightOverride(52)
				[
					SAssignNew(CommitBox, SMultiLineEditableTextBox)
					.HintText(LOCTEXT("MsgHint", "Commit message..."))
				]
			]
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
			[
				SNew(SButton).Text(LOCTEXT("Commit", "Commit staged"))
				.ButtonStyle(FAppStyle::Get(), "PrimaryButton")
				.OnClicked(this, &SLevelChangesPanel::OnCommitClicked)
			]
		]

		+ SVerticalBox::Slot().AutoHeight().Padding(6, 2, 6, 6)
		[
			SAssignNew(StatusText, STextBlock).AutoWrapText(true)
		]
	];

	Refresh();
}

// ============================================================
// Data
// ============================================================

FString SLevelChangesPanel::GetCurrentMapName() const
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!World)
	{
		return FString();
	}
	return FPaths::GetBaseFilename(World->GetOutermost()->GetName());
}

void SLevelChangesPanel::Refresh()
{
	// HEAD versions are cached; drop the cache only when HEAD moved
	// (commit from the plugin, CLI, pull, checkout...)
	const FString HeadCommit = FLevelChangesGit::GetHeadCommit();
	if (HeadCommit != LastHeadCommit)
	{
		FLevelChangesDiff::ClearCache();
		LastHeadCommit = HeadCommit;
	}

	// Keep checkboxes between refreshes
	TSet<FString> CheckedPaths;
	for (const TSharedPtr<FChangeEntry>& E : AllEntries)
	{
		if (E->bChecked) CheckedPaths.Add(E->RepoPath);
	}

	Selected.Reset();
	Diffs.Reset();
	if (DiffList.IsValid()) DiffList->RequestListRefresh();
	if (DetailHeader.IsValid()) DetailHeader->SetText(LOCTEXT("SelectHint2", "Select a change to see what exactly changed"));

	FString Error;
	if (!FLevelChangesGit::GetStatus(AllEntries, Error))
	{
		SetStatus(TEXT("Git error: ") + Error, true);
		AllEntries.Reset();
		ApplyFilter();
		return;
	}

	for (const TSharedPtr<FChangeEntry>& E : AllEntries)
	{
		E->bChecked = CheckedPaths.Contains(E->RepoPath);
	}

	ResolveLabels();
	ApplyFilter();

	int32 Dirty = 0;
	for (TObjectIterator<UPackage> It; It; ++It)
	{
		if (It->IsDirty() && It->GetName().StartsWith(TEXT("/Game/"))) ++Dirty;
	}

	SetStatus(FString::Printf(TEXT("%d changed files in repo.%s"), AllEntries.Num(),
		Dirty > 0 ? *FString::Printf(TEXT("  Warning: %d unsaved packages - save to see them here."), Dirty) : TEXT("")),
		Dirty > 0);
}

void SLevelChangesPanel::ResolveLabels()
{
	// Loaded actors by external package
	TMap<FString, AActor*> LoadedActors;
	if (UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr)
	{
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			if (UPackage* ExtPkg = It->GetExternalPackage())
			{
				LoadedActors.Add(ExtPkg->GetName(), *It);
			}
		}
	}

	IAssetRegistry& AR = FModuleManager::LoadModuleChecked<FAssetRegistryModule>("AssetRegistry").Get();

	for (const TSharedPtr<FChangeEntry>& E : AllEntries)
	{
		if (E->PackageName.IsEmpty()) continue;

		if (E->Kind == EChangeKind::Actor)
		{
			if (AActor** Found = LoadedActors.Find(E->PackageName))
			{
				E->Label = (*Found)->GetActorLabel();
				E->ClassName = (*Found)->GetClass()->GetName();
				E->ClassName.RemoveFromEnd(TEXT("_C"));
				continue;
			}

			// Not loaded (World Partition) - read actor descriptor from the asset registry
			TArray<FAssetData> Assets;
			AR.GetAssetsByPackageName(FName(*E->PackageName), Assets, true);
			if (Assets.Num() > 0)
			{
				TUniquePtr<FWorldPartitionActorDesc> Desc = FWorldPartitionActorDescUtils::GetActorDescriptorFromAssetData(Assets[0]);
				if (Desc.IsValid())
				{
					E->Label = Desc->GetActorLabel().ToString() + TEXT("  (not loaded)");
					E->ClassName = Desc->GetBaseClass().IsValid()
						? Desc->GetBaseClass().GetAssetName().ToString()
						: (Desc->GetActorNativeClass() ? Desc->GetActorNativeClass()->GetName() : FString());
					continue;
				}
			}

			if (E->Status == EChangeStatus::Deleted)
			{
				// File is gone from disk and from the Asset Registry -
				// read the actor from the HEAD version to know what was deleted
				FString HeadError;
				UPackage* HeadPkg = FLevelChangesDiff::LoadHeadPackage(*E, HeadError);
				if (AActor* OldActor = Cast<AActor>(FLevelChangesDiff::FindHeadObject(*E, HeadPkg)))
				{
					FString ClassName = OldActor->GetClass()->GetName();
					ClassName.RemoveFromEnd(TEXT("_C"));

					const FVector Loc = OldActor->GetActorLocation();
					E->Label = FString::Printf(TEXT("%s  (deleted)"), *OldActor->GetActorLabel());
					E->ClassName = ClassName;
					E->DeletedInfo = FString::Printf(TEXT("Was at X=%.0f Y=%.0f Z=%.0f"), Loc.X, Loc.Y, Loc.Z);
					if (!OldActor->GetFolderPath().IsNone())
					{
						E->DeletedInfo += TEXT(", folder: ") + OldActor->GetFolderPath().ToString();
					}
				}
				else
				{
					E->Label = TEXT("(deleted actor) ") + E->Label;
					E->DeletedInfo = TEXT("Could not read HEAD version: ") + HeadError;
				}
			}
		}
		else if (E->Kind == EChangeKind::ActorFolder)
		{
			E->ClassName = TEXT("ActorFolder");
			TArray<FAssetData> Assets;
			AR.GetAssetsByPackageName(FName(*E->PackageName), Assets, true);
			if (Assets.Num() > 0)
			{
				FString FolderLabel;
				if (Assets[0].GetTagValue(TEXT("Label"), FolderLabel) || Assets[0].GetTagValue(TEXT("FolderLabel"), FolderLabel))
				{
					E->Label = FolderLabel;
				}
			}
		}
		else if (E->Kind == EChangeKind::Asset)
		{
			TArray<FAssetData> Assets;
			AR.GetAssetsByPackageName(FName(*E->PackageName), Assets, true);
			if (Assets.Num() > 0)
			{
				E->ClassName = Assets[0].AssetClassPath.GetAssetName().ToString();
			}
		}
	}

	// Actors first, then folders, assets, other
	AllEntries.StableSort([](const TSharedPtr<FChangeEntry>& A, const TSharedPtr<FChangeEntry>& B)
	{
		if (A->Kind != B->Kind) return (uint8)A->Kind < (uint8)B->Kind;
		return A->Label < B->Label;
	});
}

void SLevelChangesPanel::ApplyFilter()
{
	FilteredEntries.Reset();
	const FString CurrentMap = GetCurrentMapName();

	for (const TSharedPtr<FChangeEntry>& E : AllEntries)
	{
		const bool bIsLevelEntry = (E->Kind == EChangeKind::Actor || E->Kind == EChangeKind::ActorFolder);

		if (bShowLevelOnly && !bIsLevelEntry) continue;
		if (bOnlyCurrentMap && bIsLevelEntry && !CurrentMap.IsEmpty() && E->MapName != CurrentMap) continue;

		switch (E->Status)
		{
		case EChangeStatus::Modified:
		case EChangeStatus::Renamed:   if (!bShowModified) continue; break;
		case EChangeStatus::Added:
		case EChangeStatus::Untracked: if (!bShowAdded) continue; break;
		case EChangeStatus::Deleted:   if (!bShowDeleted) continue; break;
		}

		if (!FilterText.IsEmpty() &&
			!E->Label.Contains(FilterText) &&
			!E->ClassName.Contains(FilterText) &&
			!E->ProjectPath.Contains(FilterText))
		{
			continue;
		}

		FilteredEntries.Add(E);
	}

	if (ChangeList.IsValid())
	{
		ChangeList->RequestListRefresh();
	}
}

void SLevelChangesPanel::SelectEntry(TSharedPtr<FChangeEntry> Entry)
{
	Selected = Entry;
	Diffs.Reset();

	if (!Entry.IsValid())
	{
		DiffList->RequestListRefresh();
		return;
	}

	FString Header = FString::Printf(TEXT("%s  [%s]  %s"), *Entry->Label,
		*LevelChangesUtils::StatusToString(Entry->Status), *Entry->ClassName);

	if (Entry->Kind == EChangeKind::Other || Entry->Kind == EChangeKind::ActorFolder)
	{
		DetailHeader->SetText(FText::FromString(Header + TEXT("\nNo property view for this file type.")));
		DiffList->RequestListRefresh();
		return;
	}

	UObject* Current = FLevelChangesDiff::FindCurrentObject(*Entry);

	FString Error;
	UObject* Head = nullptr;
	if (Entry->Status != EChangeStatus::Added && Entry->Status != EChangeStatus::Untracked)
	{
		UPackage* HeadPkg = FLevelChangesDiff::LoadHeadPackage(*Entry, Error);
		Head = FLevelChangesDiff::FindHeadObject(*Entry, HeadPkg);
	}

	if (Entry->Kind == EChangeKind::Actor && !Current && Entry->Status != EChangeStatus::Deleted)
	{
		Header += TEXT("\nActor is not loaded - load its World Partition cell to compare.");
	}
	else if (!Head && Entry->Status == EChangeStatus::Modified)
	{
		Header += TEXT("\nCould not load HEAD version: ") + Error;
	}

	if (Entry->Status == EChangeStatus::Added || Entry->Status == EChangeStatus::Untracked)
	{
		Header += TEXT("\nNew object - shown differences from class defaults.");
	}
	else if (Entry->Status == EChangeStatus::Deleted)
	{
		Header += TEXT("\nDeleted - shown values it had in HEAD.");
		if (!Entry->DeletedInfo.IsEmpty())
		{
			Header += TEXT("\n") + Entry->DeletedInfo;
		}
	}

	if (Current || Head)
	{
		FLevelChangesDiff::DiffObjects(Head, Current, Diffs, bHideEditorOnlyComponents);
		if (Diffs.Num() == 0 && Entry->Status == EChangeStatus::Modified)
		{
			Header += TEXT("\nNo editable property changes found (file was probably just re-saved).");
		}
	}

	DetailHeader->SetText(FText::FromString(Header));
	DiffList->RequestListRefresh();
}

// ============================================================
// List callbacks
// ============================================================

TSharedRef<ITableRow> SLevelChangesPanel::OnGenerateChangeRow(TSharedPtr<FChangeEntry> Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SChangeRow, Owner, Item);
}

TSharedRef<ITableRow> SLevelChangesPanel::OnGenerateDiffRow(TSharedPtr<FPropertyChange> Item, const TSharedRef<STableViewBase>& Owner)
{
	return SNew(SDiffRow, Owner, Item);
}

void SLevelChangesPanel::OnSelectionChanged(TSharedPtr<FChangeEntry> Item, ESelectInfo::Type Info)
{
	SelectEntry(Item);
}

void SLevelChangesPanel::OnRowDoubleClick(TSharedPtr<FChangeEntry> Item)
{
	if (!Item.IsValid()) return;

	if (Item->Kind == EChangeKind::Actor)
	{
		OnFocusClicked();
	}
	else if (Item->Kind == EChangeKind::Asset)
	{
		if (UObject* Obj = FLevelChangesDiff::FindCurrentObject(*Item))
		{
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(Obj);
		}
	}
}

// ============================================================
// Actions
// ============================================================

FReply SLevelChangesPanel::OnRefreshClicked()
{
	Refresh();
	return FReply::Handled();
}

FReply SLevelChangesPanel::OnFocusClicked()
{
	if (!Selected.IsValid()) return FReply::Handled();

	if (AActor* Actor = Cast<AActor>(FLevelChangesDiff::FindCurrentObject(*Selected)))
	{
		GEditor->SelectNone(false, true);
		GEditor->SelectActor(Actor, true, true);
		GEditor->MoveViewportCamerasToActor(*Actor, false);
	}
	else
	{
		SetStatus(TEXT("Actor is not loaded in the level."), true);
	}
	return FReply::Handled();
}

FReply SLevelChangesPanel::OnOpenDiffClicked()
{
	if (!Selected.IsValid()) return FReply::Handled();

	FString Error;
	UPackage* HeadPkg = FLevelChangesDiff::LoadHeadPackage(*Selected, Error);
	UObject* HeadObj = FLevelChangesDiff::FindHeadObject(*Selected, HeadPkg);
	UObject* CurrentObj = FLevelChangesDiff::FindCurrentObject(*Selected);

	if (!HeadObj || !CurrentObj)
	{
		SetStatus(TEXT("Cannot open diff: ") + (Error.IsEmpty() ? FString(TEXT("object not found")) : Error), true);
		return FReply::Handled();
	}

	FRevisionInfo OldRev;
	OldRev.Revision = TEXT("HEAD");
	FRevisionInfo NewRev;
	NewRev.Revision = TEXT("Working copy");

	FAssetToolsModule::GetModule().Get().DiffAssets(HeadObj, CurrentObj, OldRev, NewRev);
	return FReply::Handled();
}

FReply SLevelChangesPanel::OnCheckAllClicked(bool bCheck)
{
	for (const TSharedPtr<FChangeEntry>& E : FilteredEntries)
	{
		E->bChecked = bCheck;
	}
	ChangeList->RebuildList();
	return FReply::Handled();
}

TArray<FString> SLevelChangesPanel::GetCheckedRepoPaths() const
{
	TArray<FString> Paths;
	for (const TSharedPtr<FChangeEntry>& E : AllEntries)
	{
		if (E->bChecked) Paths.Add(E->RepoPath);
	}
	return Paths;
}

FReply SLevelChangesPanel::OnStageClicked()
{
	const TArray<FString> Paths = GetCheckedRepoPaths();
	if (Paths.Num() == 0)
	{
		SetStatus(TEXT("Nothing checked."), true);
		return FReply::Handled();
	}

	FString Error;
	if (FLevelChangesGit::Stage(Paths, Error))
	{
		Refresh();
		SetStatus(FString::Printf(TEXT("Staged %d files."), Paths.Num()));
	}
	else
	{
		SetStatus(TEXT("Stage failed: ") + Error, true);
	}
	return FReply::Handled();
}

FReply SLevelChangesPanel::OnUnstageClicked()
{
	const TArray<FString> Paths = GetCheckedRepoPaths();
	FString Error;
	if (FLevelChangesGit::Unstage(Paths, Error))
	{
		Refresh();
		SetStatus(FString::Printf(TEXT("Unstaged %d files."), Paths.Num()));
	}
	else
	{
		SetStatus(TEXT("Unstage failed: ") + Error, true);
	}
	return FReply::Handled();
}

FReply SLevelChangesPanel::OnCommitClicked()
{
	const FString Message = CommitBox->GetText().ToString().TrimStartAndEnd();
	if (Message.IsEmpty())
	{
		SetStatus(TEXT("Write a commit message first."), true);
		return FReply::Handled();
	}

	bool bAnyStaged = false;
	for (const TSharedPtr<FChangeEntry>& E : AllEntries)
	{
		if (E->bStaged) { bAnyStaged = true; break; }
	}
	if (!bAnyStaged)
	{
		SetStatus(TEXT("Nothing staged. Check files and press 'Stage checked' first."), true);
		return FReply::Handled();
	}

	FString Result;
	if (FLevelChangesGit::Commit(Message, Result))
	{
		CommitBox->SetText(FText::GetEmpty());
		FLevelChangesDiff::ClearCache();
		Refresh();
		SetStatus(TEXT("Committed: ") + Result.TrimStartAndEnd());
	}
	else
	{
		SetStatus(TEXT("Commit failed: ") + Result, true);
	}
	return FReply::Handled();
}

void SLevelChangesPanel::SetStatus(const FString& Text, bool bError)
{
	if (StatusText.IsValid())
	{
		StatusText->SetText(FText::FromString(Text));
		StatusText->SetColorAndOpacity(bError ? FSlateColor(FLinearColor(1.0f, 0.6f, 0.3f)) : FSlateColor::UseForeground());
	}
}

#undef LOCTEXT_NAMESPACE
