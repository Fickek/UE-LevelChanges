#include "LevelChangesDiff.h"
#include "LevelChangesGit.h"

#include "DiffUtils.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"
#include "Misc/PackagePath.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/UObjectHash.h"
#include "UObject/SoftObjectPath.h"

TMap<FString, TWeakObjectPtr<UPackage>> FLevelChangesDiff::HeadCache;

static const int32 MaxValueLen = 400;

void FLevelChangesDiff::ClearCache()
{
	HeadCache.Reset();
}

UPackage* FLevelChangesDiff::LoadHeadPackage(const FChangeEntry& Entry, FString& OutError)
{
	if (Entry.PackageName.IsEmpty())
	{
		OutError = TEXT("Not a content package");
		return nullptr;
	}
	if (Entry.Status == EChangeStatus::Untracked || Entry.Status == EChangeStatus::Added)
	{
		OutError = TEXT("New file - no HEAD version");
		return nullptr;
	}

	if (TWeakObjectPtr<UPackage>* Cached = HeadCache.Find(Entry.RepoPath))
	{
		if (Cached->IsValid())
		{
			return Cached->Get();
		}
	}

	const FString Ext = FPaths::GetExtension(Entry.ProjectPath, true);
	const FString TempFile = FPaths::ConvertRelativePathToFull(
		FPaths::DiffDir() / FString::Printf(TEXT("LevelChanges/HEAD-%s-%lld%s"),
			*FPaths::GetBaseFilename(Entry.ProjectPath), FDateTime::UtcNow().GetTicks(), *Ext));
	// Unique name each time: a previously loaded HEAD package may keep its file
	// locked, so overwriting the same file on the next Refresh would fail.

	if (!FLevelChangesGit::ExtractHeadFile(Entry.RepoPath, TempFile, OutError))
	{
		return nullptr;
	}

	const FPackagePath TempPath = FPackagePath::FromLocalPath(TempFile);
	if (TempPath.IsEmpty())
	{
		OutError = TEXT("Bad temp path");
		return nullptr;
	}

	FPackagePath OriginalPath;
	if (!FPackagePath::TryFromPackageName(Entry.PackageName, OriginalPath))
	{
		OutError = TEXT("Bad package name");
		return nullptr;
	}

	UPackage* Package = DiffUtils::LoadPackageForDiff(TempPath, OriginalPath);
	if (!Package)
	{
		OutError = TEXT("Could not load HEAD version of the package");
		return nullptr;
	}

	HeadCache.Add(Entry.RepoPath, Package);
	return Package;
}

UObject* FLevelChangesDiff::FindCurrentObject(const FChangeEntry& Entry)
{
	if (Entry.Status == EChangeStatus::Deleted || Entry.PackageName.IsEmpty())
	{
		return nullptr;
	}

	if (Entry.Kind == EChangeKind::Actor)
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!World) return nullptr;

		for (TActorIterator<AActor> It(World); It; ++It)
		{
			UPackage* ExtPkg = It->GetExternalPackage();
			if (ExtPkg && ExtPkg->GetName() == Entry.PackageName)
			{
				return *It;
			}
		}
		return nullptr;
	}

	if (Entry.Kind == EChangeKind::Asset)
	{
		const FString AssetName = FPaths::GetBaseFilename(Entry.PackageName);
		const FSoftObjectPath Path(Entry.PackageName + TEXT(".") + AssetName);
		return Path.TryLoad();
	}

	return nullptr;
}

UObject* FLevelChangesDiff::FindHeadObject(const FChangeEntry& Entry, UPackage* HeadPackage)
{
	if (!HeadPackage) return nullptr;

	TArray<UObject*> Objects;
	GetObjectsWithPackage(HeadPackage, Objects); // nested objects included by default

	if (Entry.Kind == EChangeKind::Actor)
	{
		for (UObject* Obj : Objects)
		{
			if (AActor* A = Cast<AActor>(Obj))
			{
				return A;
			}
		}
		return nullptr;
	}

	const FString AssetName = FPaths::GetBaseFilename(Entry.PackageName);
	for (UObject* Obj : Objects)
	{
		if (Obj->GetFName() == FName(*AssetName) && Obj->GetOuter() == HeadPackage)
		{
			return Obj;
		}
	}
	// fallback: first top-level asset
	for (UObject* Obj : Objects)
	{
		if (Obj->GetOuter() == HeadPackage && Obj->IsAsset())
		{
			return Obj;
		}
	}
	return nullptr;
}

static FString ExportValue(const FProperty* Prop, const UObject* Obj)
{
	FString Value;
	Prop->ExportText_InContainer(0, Value, Obj, nullptr, const_cast<UObject*>(Obj), PPF_None);
	return Value;
}

static bool ShouldDiffProperty(const FProperty* Prop)
{
	if (Prop->HasAnyPropertyFlags(CPF_Transient | CPF_DuplicateTransient | CPF_Deprecated | CPF_NonPIEDuplicateTransient))
	{
		return false;
	}
	static const TSet<FName> AlwaysInclude = { TEXT("ActorLabel"), TEXT("FolderPath") };
	if (AlwaysInclude.Contains(Prop->GetFName()))
	{
		return true;
	}
	return Prop->HasAnyPropertyFlags(CPF_Edit);
}

static FString Shorten(const FString& S)
{
	return S.Len() > MaxValueLen ? S.Left(MaxValueLen) + TEXT(" ...") : S;
}

void FLevelChangesDiff::DiffSingleObject(const UObject* Old, const UObject* New, const FString& Prefix,
	const FString& OldRoot, const FString& NewRoot, TArray<TSharedPtr<FPropertyChange>>& Out)
{
	const UObject* Reference = New ? New : Old;
	if (!Reference) return;

	for (TFieldIterator<FProperty> It(Reference->GetClass()); It; ++It)
	{
		const FProperty* Prop = *It;
		if (!ShouldDiffProperty(Prop)) continue;

		FString OldStr, NewStr;

		if (Old)
		{
			if (const FProperty* OldProp = (Old->GetClass() == Reference->GetClass())
				? Prop : FindFProperty<FProperty>(Old->GetClass(), Prop->GetFName()))
			{
				OldStr = ExportValue(OldProp, Old);
			}
		}
		if (New)
		{
			NewStr = ExportValue(Prop, New);
		}

		// Old object lives in a temp package: unify paths so subobject refs compare equal
		if (!OldRoot.IsEmpty() && !NewRoot.IsEmpty())
		{
			OldStr.ReplaceInline(*OldRoot, *NewRoot, ESearchCase::CaseSensitive);
		}

		if (OldStr != NewStr)
		{
			TSharedPtr<FPropertyChange> C = MakeShared<FPropertyChange>();
			C->Property = Prefix + Prop->GetName();
			C->OldValue = Old ? Shorten(OldStr) : TEXT("-");
			C->NewValue = New ? Shorten(NewStr) : TEXT("-");
			Out.Add(C);
		}
	}
}

static void CollectComponents(const UObject* Owner, TMap<FName, const UActorComponent*>& Out, bool bIgnoreEditorOnly)
{
	if (!Owner) return;
	TArray<UObject*> Subs;
	GetObjectsWithOuter(Owner, Subs); // nested objects included by default
	for (UObject* S : Subs)
	{
		if (const UActorComponent* C = Cast<UActorComponent>(S))
		{
			if (C->IsTemplate())
			{
				continue;
			}
			if (bIgnoreEditorOnly && (C->IsEditorOnly() || C->HasAnyFlags(RF_Transient)))
			{
				continue;
			}
			Out.Add(C->GetFName(), C);
		}
	}
}

void FLevelChangesDiff::DiffObjects(const UObject* Old, const UObject* New, TArray<TSharedPtr<FPropertyChange>>& Out,
	bool bIgnoreEditorOnlyComponents)
{
	Out.Reset();

	const UObject* Main = New ? New : Old;
	if (!Main) return;

	// New object without HEAD version: compare to class defaults
	const bool bCompareToDefaults = (Old == nullptr && New != nullptr);
	const UObject* Base = bCompareToDefaults ? New->GetClass()->GetDefaultObject() : Old;

	const FString OldRoot = (Old && New) ? Old->GetPathName() : FString();
	const FString NewRoot = (Old && New) ? New->GetPathName() : FString();
	const FString OldPkg = (Old && New) ? Old->GetOutermost()->GetName() : FString();
	const FString NewPkg = (Old && New) ? New->GetOutermost()->GetName() : FString();

	DiffSingleObject(Base, New, FString(), OldRoot, NewRoot, Out);

	// Components (only for actors)
	if (Main->IsA<AActor>())
	{
		TMap<FName, const UActorComponent*> OldComps, NewComps;
		CollectComponents(Old, OldComps, bIgnoreEditorOnlyComponents);
		CollectComponents(New, NewComps, bIgnoreEditorOnlyComponents);

		TSet<FName> AllNames;
		for (auto& P : OldComps) AllNames.Add(P.Key);
		for (auto& P : NewComps) AllNames.Add(P.Key);

		for (const FName& Name : AllNames)
		{
			const UActorComponent* OC = OldComps.FindRef(Name);
			const UActorComponent* NC = NewComps.FindRef(Name);

			if (bCompareToDefaults && NC)
			{
				OC = Cast<UActorComponent>(NC->GetArchetype());
			}

			if (!bCompareToDefaults && (!OC || !NC))
			{
				TSharedPtr<FPropertyChange> C = MakeShared<FPropertyChange>();
				C->Property = TEXT("[Component] ") + Name.ToString();
				C->OldValue = OC ? TEXT("exists") : TEXT("-");
				C->NewValue = NC ? TEXT("exists") : TEXT("-");
				Out.Add(C);
				continue;
			}

			DiffSingleObject(OC, NC, Name.ToString() + TEXT("."), OldRoot, NewRoot, Out);
		}
	}

	// Unify package names in values too (asset refs inside the same package)
	if (!OldPkg.IsEmpty())
	{
		Out.RemoveAll([&](const TSharedPtr<FPropertyChange>& C)
		{
			FString O = C->OldValue;
			O.ReplaceInline(*OldPkg, *NewPkg, ESearchCase::CaseSensitive);
			return O == C->NewValue;
		});
	}
}
