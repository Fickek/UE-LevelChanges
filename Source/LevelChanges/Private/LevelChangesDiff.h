#pragma once

#include "CoreMinimal.h"
#include "LevelChangesTypes.h"

class AActor;
class UPackage;

class FLevelChangesDiff
{
public:
	/** Loads the HEAD version of the entry's package into a temporary package. Cached. */
	static UPackage* LoadHeadPackage(const FChangeEntry& Entry, FString& OutError);

	/** Current (working copy) object for the entry: actor in the editor world or the asset. */
	static UObject* FindCurrentObject(const FChangeEntry& Entry);

	/** Object of the same entry inside the HEAD package. */
	static UObject* FindHeadObject(const FChangeEntry& Entry, UPackage* HeadPackage);

	/** Builds a property-level list of changes. Old may be null (new object -> compared to defaults). */
	static void DiffObjects(const UObject* Old, const UObject* New, TArray<TSharedPtr<FPropertyChange>>& Out);

	static void ClearCache();

private:
	static void DiffSingleObject(const UObject* Old, const UObject* New, const FString& Prefix,
		const FString& OldRoot, const FString& NewRoot, TArray<TSharedPtr<FPropertyChange>>& Out);

	static TMap<FString, TWeakObjectPtr<UPackage>> HeadCache;
};
