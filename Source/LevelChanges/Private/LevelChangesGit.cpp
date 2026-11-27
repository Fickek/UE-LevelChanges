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
		E->bStaged = (X != TEXT(' ') && X != TEXT('?'));
		E->bPartlyStaged = E->bStaged && (Y != TEXT(' '));

		ClassifyEntry(*E);
		OutEntries.Add(E);
	}

	return true;
}

static bool IsLfsPointer(const FString& File)
{
	if (IFileManager::Get().FileSize(*File) >= 1024)
	{
		return false;
	}
	FString Text;
	return FFileHelper::LoadFileToString(Text, *File) && Text.StartsWith(TEXT("version https://git-lfs"));
}

static int32 RunCmd(const FString& Inner, FString& OutStdErr)
{
	// ExecProcess returns stdout as text, which breaks binary files,
	// so all binary output is redirected to files through cmd.
	int32 ReturnCode = -1;
	FString StdOut;
	const FString Cmd = FString::Printf(TEXT("/s /c \"%s\""), *Inner);
	FPlatformProcess::ExecProcess(TEXT("cmd.exe"), *Cmd, &ReturnCode, &StdOut, &OutStdErr, *FLevelChangesGit::GetProjectDir());
	return ReturnCode;
}

bool FLevelChangesGit::ExtractHeadFile(const FString& RepoPath, const FString& OutFile, FString& OutError)
{
	const FString FullOut = FPaths::ConvertRelativePathToFull(OutFile);
	const FString ProjectDir = GetProjectDir();
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FullOut), true);
	IFileManager::Get().Delete(*FullOut, false, true, true);

	// 1) Raw blob from HEAD
	FString StdErr;
	const int32 Code = RunCmd(FString::Printf(TEXT("\"%s\" -C \"%s\" show \"HEAD:%s\" > \"%s\""),
		GitExecutable, *ProjectDir, *RepoPath, *FullOut), StdErr);

	if (Code != 0 || IFileManager::Get().FileSize(*FullOut) <= 0)
	{
		OutError = StdErr.IsEmpty() ? TEXT("File does not exist in HEAD (new file?)") : StdErr.TrimStartAndEnd();
		return false;
	}

	// 2) .uasset files are often stored in Git LFS: the blob is only a small pointer.
	//    Only then run "git lfs smudge", so repos without LFS don't need git-lfs installed.
	if (IsLfsPointer(FullOut))
	{
		const FString Smudged = FullOut + TEXT(".lfs");
		StdErr.Reset();
		const int32 LfsCode = RunCmd(FString::Printf(TEXT("\"%s\" -C \"%s\" lfs smudge \"%s\" < \"%s\" > \"%s\""),
			GitExecutable, *ProjectDir, *RepoPath, *FullOut, *Smudged), StdErr);

		if (LfsCode != 0 || IFileManager::Get().FileSize(*Smudged) <= 0 || IsLfsPointer(Smudged))
		{
			OutError = TEXT("File is in Git LFS but could not be downloaded. Install git-lfs and run 'git lfs fetch'. ") + StdErr.TrimStartAndEnd();
			return false;
		}
		IFileManager::Get().Move(*FullOut, *Smudged, true, true);
	}
	return true;
}

FString FLevelChangesGit::GetHeadCommit()
{
	FString Out, Err;
	return Run(TEXT("rev-parse HEAD"), Out, Err) ? Out.TrimStartAndEnd() : FString();
}

bool FLevelChangesGit::RunWithPathspecFile(const FString& Command, const TArray<FString>& RepoPaths, FString& OutError)
{
	if (RepoPaths.Num() == 0) return true;

	// Paths go through a file: hundreds of One-File-Per-Actor paths would
	// exceed the Windows command line limit.
	const FString ListFile = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("LevelChanges/Pathspec.txt"));
	FString Content;
	for (const FString& P : RepoPaths)
	{
		Content += TEXT(":(top)") + P + TEXT("\n");
	}
	FFileHelper::SaveStringToFile(Content, *ListFile, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);

	FString Out;
	return Run(FString::Printf(TEXT("%s --pathspec-from-file=\"%s\""), *Command, *ListFile), Out, OutError);
}

bool FLevelChangesGit::Stage(const TArray<FString>& RepoPaths, FString& OutError)
{
	return RunWithPathspecFile(TEXT("add -A"), RepoPaths, OutError);
}

bool FLevelChangesGit::Unstage(const TArray<FString>& RepoPaths, FString& OutError)
{
	return RunWithPathspecFile(TEXT("restore --staged"), RepoPaths, OutError);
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
