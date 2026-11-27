#include "LevelChangesGit.h"
#include "HAL/PlatformProcess.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"

// If git is not in PATH, put the full path here, e.g. TEXT("C:/Program Files/Git/cmd/git.exe")
static const TCHAR* GitExecutable = TEXT("git");

FString FLevelChangesGit::GetProjectDir()
{
	FString Dir = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir());
	FPaths::NormalizeDirectoryName(Dir);
	return Dir;
}

bool FLevelChangesGit::Run(const FString& Args, FString& OutStdOut, FString& OutStdErr)
{
	int32 ReturnCode = -1;
	const FString ProjectDir = GetProjectDir();
	const FString FullArgs = FString::Printf(TEXT("-C \"%s\" %s"), *ProjectDir, *Args);

	const bool bLaunched = FPlatformProcess::ExecProcess(GitExecutable, *FullArgs, &ReturnCode, &OutStdOut, &OutStdErr, *ProjectDir);
	if (!bLaunched)
	{
		OutStdErr = TEXT("Could not launch git. Make sure git is in PATH or set GitExecutable in LevelChangesGit.cpp");
		return false;
	}
	return ReturnCode == 0;
}

FString FLevelChangesGit::GetRepoPrefix()
{
	FString Out, Err;
	if (Run(TEXT("rev-parse --show-prefix"), Out, Err))
	{
		return Out.TrimStartAndEnd();
	}
	return FString();
}

FString FLevelChangesGit::QuotePathspec(const FString& RepoPath)
{
	// ":(top)" makes the path relative to the repo root regardless of working dir
	return FString::Printf(TEXT("\":(top)%s\""), *RepoPath);
}

static void ClassifyEntry(FChangeEntry& E)
{
	const FString& P = E.ProjectPath;

	if (P.StartsWith(TEXT("Content/")) && (P.EndsWith(TEXT(".uasset")) || P.EndsWith(TEXT(".umap"))))
	{
		FString Rel = P.Mid(8); // after "Content/"
		Rel = FPaths::ChangeExtension(Rel, TEXT(""));
		if (Rel.EndsWith(TEXT(".")))
		{
			Rel.LeftChopInline(1);
		}
		E.PackageName = TEXT("/Game/") + Rel;

		if (Rel.StartsWith(TEXT("__ExternalActors__/")))
		{
			E.Kind = EChangeKind::Actor;
		}
		else if (Rel.StartsWith(TEXT("__ExternalObjects__/")))
		{
			E.Kind = EChangeKind::ActorFolder;
		}
		else
		{
			E.Kind = EChangeKind::Asset;
		}

		// Map name: folder ending with the map name before the hash subfolders
		// __ExternalActors__/<map path>/<X>/<YY>/<HASH>
		if (E.Kind == EChangeKind::Actor || E.Kind == EChangeKind::ActorFolder)
		{
			TArray<FString> Parts;
			Rel.ParseIntoArray(Parts, TEXT("/"));
			if (Parts.Num() >= 4)
			{
				E.MapName = Parts[Parts.Num() - 4];
			}
		}
	}
	else
	{
		E.Kind = EChangeKind::Other;
	}

	E.Label = FPaths::GetBaseFilename(P);
}

bool FLevelChangesGit::GetStatus(TArray<TSharedPtr<FChangeEntry>>& OutEntries, FString& OutError)
{
	OutEntries.Reset();

	const FString Prefix = GetRepoPrefix();

	// No -z: ExecProcess cuts the output at the first NUL character.
	// core.quotePath=false keeps non-ASCII paths readable.
	FString Out, Err;
	if (!Run(TEXT("-c core.quotePath=false status --porcelain -uall -- ."), Out, Err))
	{
		OutError = Err.IsEmpty() ? TEXT("git status failed") : Err;
		return false;
	}

	TArray<FString> Items;
	Out.ParseIntoArrayLines(Items, true);

	for (int32 i = 0; i < Items.Num(); ++i)
	{
		const FString& Item = Items[i];
		if (Item.Len() < 4)
		{
			continue;
		}

		const TCHAR X = Item[0]; // index
		const TCHAR Y = Item[1]; // worktree
		FString Path = Item.Mid(3);

		// Rename: "old -> new"
		int32 ArrowIdx = Path.Find(TEXT(" -> "));
		if ((X == TEXT('R') || Y == TEXT('R')) && ArrowIdx != INDEX_NONE)
		{
			Path = Path.Mid(ArrowIdx + 4);
		}

		// Paths with spaces/special chars are quoted
		Path.TrimStartAndEndInline();
		if (Path.Len() >= 2 && Path.StartsWith(TEXT("\"")) && Path.EndsWith(TEXT("\"")))
		{
			Path = Path.Mid(1, Path.Len() - 2).Replace(TEXT("\\\""), TEXT("\""));
		}

		TSharedPtr<FChangeEntry> E = MakeShared<FChangeEntry>();
		E->RepoPath = Path;
		E->ProjectPath = (!Prefix.IsEmpty() && Path.StartsWith(Prefix)) ? Path.Mid(Prefix.Len()) : Path;

		if (X == TEXT('?'))
		{
			E->Status = EChangeStatus::Untracked;
		}
		else
		{
			const TCHAR Code = (X != TEXT(' ')) ? X : Y;
			switch (Code)
			{
			case TEXT('A'): E->Status = EChangeStatus::Added; break;
			case TEXT('D'): E->Status = EChangeStatus::Deleted; break;
			case TEXT('R'): E->Status = EChangeStatus::Renamed; break;
			default:        E->Status = EChangeStatus::Modified; break;
			}
			if (Y == TEXT('D'))
			{
				E->Status = EChangeStatus::Deleted;
			}
		}

		// Staged = index has the change and worktree has nothing on top
		E->bStaged = (X != TEXT(' ') && X != TEXT('?')) && (Y == TEXT(' '));

		ClassifyEntry(*E);
		OutEntries.Add(E);
	}

	return true;
}

bool FLevelChangesGit::ExtractHeadFile(const FString& RepoPath, const FString& OutFile, FString& OutError)
{
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutFile), true);
	IFileManager::Get().Delete(*OutFile, false, true, true);

	// ExecProcess returns stdout as text, which breaks binary files,
	// so redirect to a file through cmd.
	// .uasset files are usually stored in Git LFS: "git show" returns only a small
	// pointer file, so the output is piped through "git lfs smudge" to get the real content.
	// For non-LFS files smudge passes the data through unchanged.
	const FString ProjectDir = GetProjectDir();
	const FString Cmd = FString::Printf(
		TEXT("/s /c \"\"%s\" -C \"%s\" show \"HEAD:%s\" | \"%s\" -C \"%s\" lfs smudge \"%s\" > \"%s\"\""),
		GitExecutable, *ProjectDir, *RepoPath,
		GitExecutable, *ProjectDir, *RepoPath,
		*FPaths::ConvertRelativePathToFull(OutFile));

	int32 ReturnCode = -1;
	FString StdOut, StdErr;
	FPlatformProcess::ExecProcess(TEXT("cmd.exe"), *Cmd, &ReturnCode, &StdOut, &StdErr, *ProjectDir);

	if (ReturnCode != 0 || IFileManager::Get().FileSize(*OutFile) <= 0)
	{
		OutError = StdErr.IsEmpty() ? TEXT("File does not exist in HEAD (new file?)") : StdErr;
		return false;
	}

	// Still an LFS pointer -> git-lfs is not installed or the object is not downloaded
	FString Head;
	if (IFileManager::Get().FileSize(*OutFile) < 512 && FFileHelper::LoadFileToString(Head, *OutFile)
		&& Head.StartsWith(TEXT("version https://git-lfs")))
	{
		OutError = TEXT("Got a Git LFS pointer instead of the file. Install git-lfs and run 'git lfs fetch'.");
		return false;
	}
	return true;
}

bool FLevelChangesGit::Stage(const TArray<FString>& RepoPaths, FString& OutError)
{
	if (RepoPaths.Num() == 0) return true;

	FString Args = TEXT("add -A --");
	for (const FString& P : RepoPaths)
	{
		Args += TEXT(" ") + QuotePathspec(P);
	}
	FString Out;
	return Run(Args, Out, OutError);
}

bool FLevelChangesGit::Unstage(const TArray<FString>& RepoPaths, FString& OutError)
{
	if (RepoPaths.Num() == 0) return true;

	FString Args = TEXT("restore --staged --");
	for (const FString& P : RepoPaths)
	{
		Args += TEXT(" ") + QuotePathspec(P);
	}
	FString Out;
	return Run(Args, Out, OutError);
}

bool FLevelChangesGit::Commit(const FString& Message, FString& OutResult)
{
	// Message via file: no problems with quotes, new lines and Cyrillic
	const FString MsgFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("LevelChanges/CommitMsg.txt"));
	FFileHelper::SaveStringToFile(Message, *MsgFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

	FString Out, Err;
	const bool bOk = Run(FString::Printf(TEXT("commit -F \"%s\""), *MsgFile), Out, Err);
	OutResult = bOk ? Out : (Err.IsEmpty() ? Out : Err);
	return bOk;
}
