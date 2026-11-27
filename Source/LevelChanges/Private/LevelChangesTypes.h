#pragma once

#include "CoreMinimal.h"

enum class EChangeStatus : uint8
{
	Modified,
	Added,
	Deleted,
	Renamed,
	Untracked
};

enum class EChangeKind : uint8
{
	Actor,        // Content/__ExternalActors__/...
	ActorFolder,  // Content/__ExternalObjects__/...
	Asset,        // any other .uasset / .umap
	Other         // config, source, etc.
};

struct FChangeEntry
{
	EChangeStatus Status = EChangeStatus::Modified;
	EChangeKind Kind = EChangeKind::Other;

	bool bStaged = false;     // already in git index
	bool bPartlyStaged = false; // in index, but changed again after staging
	bool bChecked = false;    // checkbox in UI

	FString RepoPath;         // path relative to repo root (for git commands)
	FString ProjectPath;      // path relative to project dir
	FString PackageName;      // /Game/... (empty for non-content files)

	FString Label;            // actor label or asset name
	FString ClassName;
	FString MapName;          // map the external actor belongs to
	FString DeletedInfo;      // location/folder of a deleted actor (from HEAD)
};

struct FPropertyChange
{
	FString Property;
	FString OldValue;
	FString NewValue;
};

namespace LevelChangesUtils
{
	inline FString StatusToString(EChangeStatus S)
	{
		switch (S)
		{
		case EChangeStatus::Modified:  return TEXT("Modified");
		case EChangeStatus::Added:     return TEXT("Added");
		case EChangeStatus::Deleted:   return TEXT("Deleted");
		case EChangeStatus::Renamed:   return TEXT("Renamed");
		case EChangeStatus::Untracked: return TEXT("New");
		}
		return TEXT("?");
	}

	inline FLinearColor StatusColor(EChangeStatus S)
	{
		switch (S)
		{
		case EChangeStatus::Modified:  return FLinearColor(1.0f, 0.75f, 0.2f);
		case EChangeStatus::Added:
		case EChangeStatus::Untracked: return FLinearColor(0.3f, 0.9f, 0.3f);
		case EChangeStatus::Deleted:   return FLinearColor(1.0f, 0.3f, 0.3f);
		case EChangeStatus::Renamed:   return FLinearColor(0.4f, 0.7f, 1.0f);
		}
		return FLinearColor::White;
	}
}
