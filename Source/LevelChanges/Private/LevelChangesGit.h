#pragma once

#include "CoreMinimal.h"
#include "LevelChangesTypes.h"

class FLevelChangesGit
{
public:
	/** Runs "git <Args>" in the project directory. */
	static bool Run(const FString& Args, FString& OutStdOut, FString& OutStdErr);

	/** Reads "git status" and fills entries (labels are resolved later). */
	static bool GetStatus(TArray<TSharedPtr<FChangeEntry>>& OutEntries, FString& OutError);

	/** Writes the HEAD version of a file to OutFile (binary-safe). */
	static bool ExtractHeadFile(const FString& RepoPath, const FString& OutFile, FString& OutError);

	static bool Stage(const TArray<FString>& RepoPaths, FString& OutError);
	static bool Unstage(const TArray<FString>& RepoPaths, FString& OutError);
	static bool Commit(const FString& Message, FString& OutResult);

	static FString GetProjectDir();

	/** Hash of the current HEAD commit (empty if none). */
	static FString GetHeadCommit();

private:
	static FString QuotePathspec(const FString& RepoPath);
	static bool RunWithPathspecFile(const FString& Command, const TArray<FString>& RepoPaths, FString& OutError);
	static FString GetRepoPrefix();
};
