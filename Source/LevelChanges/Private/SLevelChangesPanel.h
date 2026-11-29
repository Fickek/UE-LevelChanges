#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"
#include "LevelChangesTypes.h"

class SMultiLineEditableTextBox;
class STextBlock;
class SSearchBox;

class SLevelChangesPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLevelChangesPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	// --- data ---
	void Refresh();
	void ResolveLabels();
	void ApplyFilter();
	void SelectEntry(TSharedPtr<FChangeEntry> Entry);
	FString GetCurrentMapName() const;

	// --- list ---
	TSharedRef<ITableRow> OnGenerateChangeRow(TSharedPtr<FChangeEntry> Item, const TSharedRef<STableViewBase>& Owner);
	TSharedRef<ITableRow> OnGenerateDiffRow(TSharedPtr<FPropertyChange> Item, const TSharedRef<STableViewBase>& Owner);
	void OnSelectionChanged(TSharedPtr<FChangeEntry> Item, ESelectInfo::Type Info);
	void OnRowDoubleClick(TSharedPtr<FChangeEntry> Item);

	// --- actions ---
	FReply OnRefreshClicked();
	FReply OnFocusClicked();
	FReply OnOpenDiffClicked();
	FReply OnCheckAllClicked(bool bCheck);
	FReply OnStageClicked();
	FReply OnUnstageClicked();
	FReply OnCommitClicked();

	TArray<FString> GetCheckedRepoPaths() const;
	void SetStatus(const FString& Text, bool bError = false);

	// --- state ---
	TArray<TSharedPtr<FChangeEntry>> AllEntries;
	TArray<TSharedPtr<FChangeEntry>> FilteredEntries;
	TArray<TSharedPtr<FPropertyChange>> Diffs;
	TSharedPtr<FChangeEntry> Selected;

	FString FilterText;
	FString LastHeadCommit;
	bool bOnlyCurrentMap = true;
	bool bShowLevelOnly = false;
	bool bShowModified = true;
	bool bShowAdded = true;
	bool bShowDeleted = true;
	bool bHideEditorOnlyComponents = true;

	TSharedPtr<SListView<TSharedPtr<FChangeEntry>>> ChangeList;
	TSharedPtr<SListView<TSharedPtr<FPropertyChange>>> DiffList;
	TSharedPtr<STextBlock> DetailHeader;
	TSharedPtr<STextBlock> StatusText;
	TSharedPtr<SMultiLineEditableTextBox> CommitBox;
};
