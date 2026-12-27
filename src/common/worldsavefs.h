#pragma once
/* A WORLD'S SAVES - the file work (worldsave.h has the rules, worldsavemerge.h the files made from two worlds). Used by the world server
   and driven for real by the offline suite. Windows calls through u8file.h (UTF-8 paths). C++03 (VS2010).

   MAKING A SAVE: SliceBegin makes its folder "<name>.part", copies the small files and lists the box records' side files; SliceRecords
   lists the records and the players' own records; SliceRun links what is listed, a few files at a time, while the world goes on, then
   writes the notes file and gives the folder its name. A LISTED FILE IS LINKED BEFORE IT IS REPLACED OR DELETED (SliceTouch, called by
   the one road all of them are replaced by), so the save is the world at the moment the lists were made. Where Windows gives no link the
   file is copied. Only files that are replaced by a rename, never written in place, are linked (worldsave.h FileRules).
   KILLED AT ANY STEP: what is left is "<name>.part", which no list shows; SavesLeftovers names it for the next start to remove.

   LOADING A SAVE: LoadPrepare makes the loaded world whole in "<world folder>.loading", the stage (the world is only read; what a save
   links is linked from the save again, the rest copied, so the save stays as it is while the loaded world is played on), LoadSwap renames the
   world to "<name> - before loading <n>", then the stage to the world folder, then writes that new name into the old world's world.txt.
   KILLED before the first rename: the world is as it was and the stage is a leftover. Between the renames: LoadRepair does the second.
   After it: LoadRepair writes the old world's name. A folder is a stage by the mark in it (StageIs), never by its name alone. */
#include "../coop-plugin/u8file.h"
#include <ctime>
#include "fileprobe.h"
#include "updatecopy.h"        /* upcopy::RemoveTree, ReadAll, WriteAll */
#include "worldsavemerge.h"

namespace worldsave {

enum FsResult { kFsOk = 0, kFsFailed = 1, kFsDiskFull = 2, kFsLocked = 3, kFsStopped = 4 /* asked to give up */, kFsNoSave = 5, kFsUnreadable = 6,
                kFsNoName = 7, kFsHalfway = 8, kFsKilled = 9 /* the suite's stand-in for a kill: nothing is tidied */ };
struct Fs
{
    bool (*step)(void* arg, const char* name); void* stepArg;              /* the suite: false = the process ends here */
    BOOL (*link)(const std::string& to, const std::string& from);          /* the suite: a link Windows refuses (0 = CreateHardLinkW) */
    BOOL (*flush)(const std::string& path);                                /* the suite: sees each flush, FALSE = refused (0 = just flushed) */
    BOOL (*spare)(unsigned long long need);                                /* the suite: a full disk (0 = the free space is asked) */
    volatile LONG* stop;                                                   /* raised: give up at the next file */
    void (*tick)(unsigned long long done, unsigned long long total);
    DWORD retryMs;                                                         /* how long a refusal that may pass is tried again */
    std::string why; DWORD err;
    Fs() : step(0), stepArg(0), link(0), flush(0), spare(0), stop(0), tick(0), retryMs(4000), err(0) {}
    bool Step(const char* name) { return step == 0 || step(stepArg, name); }
    int Fail(int r, const std::string& what) { why = what; return r; }
    int FailLast(const std::string& what) { err = ::GetLastError(); return FailErr(what); }
    int FailErr(const std::string& what)
    {
        why = what + " (Windows error " + Num(err) + ")";
        if (err == ERROR_DISK_FULL || err == ERROR_HANDLE_DISK_FULL || err == 1295 /* ERROR_DISK_QUOTA_EXCEEDED */) return kFsDiskFull;
        return (err == ERROR_SHARING_VIOLATION || err == ERROR_LOCK_VIOLATION || err == ERROR_ACCESS_DENIED) ? kFsLocked : kFsFailed;
    }
};
inline bool FsDirThere(const std::string& p) { const DWORD a = U8GetFileAttributes(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0; }
inline bool FsThere(const std::string& p) { return U8GetFileAttributes(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
struct FsEntry { std::string name; bool dir, link; unsigned long long size; FsEntry() : dir(false), link(false), size(0ULL) {} };
/* false = the folder could not be listed to its end */
inline bool FsList(const std::string& dir, std::vector<FsEntry>* out)
{
    out->clear();
    U8FindData fd; const HANDLE h = U8FindFirstFile((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    do
    {
        FsEntry e; e.name = fd.cFileName;
        if (e.name == "." || e.name == "..") continue;
        e.dir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        e.link = e.dir && (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        e.size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        out->push_back(e);
    } while (U8FindNextFile(h, &fd));
    const DWORD e = ::GetLastError();
    ::FindClose(h);
    ::SetLastError(e);
    return e == ERROR_NO_MORE_FILES;
}
/* a file or folder moved, tried again while Windows refuses it for a moment (a virus scanner or the search indexer has a file open) */
inline bool FsMove(Fs* fs, const std::string& from, const std::string& to, DWORD flags = 0)
{
    const DWORD t0 = ::GetTickCount();
    for (;;)
    {
        if (U8MoveFileEx(from.c_str(), to.c_str(), flags | MOVEFILE_WRITE_THROUGH)) return true;
        const DWORD e = ::GetLastError();
        const bool passes = e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION || e == ERROR_ACCESS_DENIED;
        if (!passes || ::GetTickCount() - t0 >= fs->retryMs) { ::SetLastError(e); return false; }
        ::Sleep(50);
    }
}
/* a text file written whole beside path, then put in its place */
inline bool FsWriteText(const std::string& path, const std::string& text) { return upcopy::WriteReplace(path, text); }
/* 1 read, 0 not there, -1 there and not readable */
inline int FsReadText(const std::string& path, std::string* out)
{
    out->clear();
    if (upcopy::ReadAll(path, out)) return 1;
    const DWORD e = ::GetLastError();
    const bool none = e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND;
    ::SetLastError(e);
    return none ? 0 : -1;
}
/* One file copied while another thread or program may have it open; its last-write time goes along. The copy is not flushed.
   *gone = the source was not there. */
inline int FsCopy(Fs* fs, const std::string& from, const std::string& to, unsigned long long* bytes, bool* gone)
{
    *gone = false; *bytes = 0ULL;
    const DWORD t0 = ::GetTickCount();
    HANDLE in;
    for (;;)
    {
        in = U8CreateFile(from.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, 0);
        if (in != INVALID_HANDLE_VALUE) break;
        const DWORD e = ::GetLastError();
        if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) { *gone = true; ::SetLastError(e); return fs->FailLast("could not find " + from); }
        if ((e != ERROR_SHARING_VIOLATION && e != ERROR_LOCK_VIOLATION && e != ERROR_ACCESS_DENIED) || ::GetTickCount() - t0 >= fs->retryMs)
        { ::SetLastError(e); return fs->FailLast("could not read " + from); }
        ::Sleep(50);
    }
    upcopy::Handle hin(in);
    upcopy::Handle hout(U8CreateFile(to.c_str(), GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0));
    if (!hout.Ok()) return fs->FailLast("could not make " + to);
    std::vector<char> buf(65536);
    for (;;)
    {
        DWORD got = 0, put = 0;
        if (!::ReadFile(in, &buf[0], (DWORD)buf.size(), &got, 0)) return fs->FailLast("could not read " + from);
        if (got == 0) break;
        if (!::WriteFile(hout.h, &buf[0], got, &put, 0)) return fs->FailLast("could not write " + to);
        if (put != got) { fs->err = ERROR_DISK_FULL; return fs->FailErr("could not write " + to); }
        *bytes += got;
    }
    FILETIME w;
    if (::GetFileTime(in, 0, 0, &w)) ::SetFileTime(hout.h, 0, 0, &w);
    return kFsOk;
}
inline bool FsFlush(Fs* fs, const std::string& path)
{
    if (fs->flush != 0 && !fs->flush(path)) return false;
    upcopy::Handle h(U8CreateFile(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0));
    return h.Ok() && ::FlushFileBuffers(h.h) != 0;
}
inline bool FsMakeDir(const std::string& dir)
{
    if (FsDirThere(dir) || U8CreateDirectory(dir.c_str(), 0)) return true;
    const DWORD e = ::GetLastError();
    const bool there = FsDirThere(dir);
    ::SetLastError(e);
    return there;
}
/* the disk dir is on has need bytes free (a disk that does not say has) */
inline bool FsSpare(Fs* fs, const std::string& dir, unsigned long long need)
{
    if (fs->spare != 0) return fs->spare(need) != 0;
    ULARGE_INTEGER spare;
    return !::GetDiskFreeSpaceExW(U8W(dir.c_str()).c_str(), &spare, 0, 0) || spare.QuadPart >= need;
}
inline unsigned long long SpareWanted(unsigned long long bytes) { return bytes + bytes / 10 + 16ULL * 1024 * 1024; }

/* ---- the saves on disk ---- */
/* every whole save in savesDir, whichever world's (ListOf picks a world's own) */
inline std::vector<SaveRow> SavesFound(const std::string& savesDir)
{
    std::vector<SaveRow> out; std::vector<FsEntry> l;
    FsList(savesDir, &l);
    for (size_t i = 0; i < l.size(); ++i)
    {
        SaveRow r; std::string t;
        if (!l[i].dir || l[i].link || !FolderNameParse(l[i].name, 0) || FsReadText(savesDir + "\\" + l[i].name + "\\" + kNotesFile, &t) != 1 || !NotesParse(t, &r.notes)) continue;
        r.folder = l[i].name;
        out.push_back(r);
    }
    return out;
}
/* the folders of saves that were not finished, or not removed to the end */
inline std::vector<std::string> SavesLeftovers(const std::string& savesDir)
{
    std::vector<std::string> out; std::vector<FsEntry> l;
    FsList(savesDir, &l);
    for (size_t i = 0; i < l.size(); ++i) if (l[i].dir && !l[i].link && PartNameIs(l[i].name)) out.push_back(savesDir + "\\" + l[i].name);
    return out;
}
inline std::string SaveNameAt(long long unix, int kind)
{
    const time_t t = (time_t)unix; const struct tm* const g = std::gmtime(&t);
    return g == 0 ? std::string() : FolderName(g->tm_year + 1900, g->tm_mon + 1, g->tm_mday, g->tm_hour, g->tm_min, g->tm_sec, kind);
}
/* the name of a save made at unix: that second's, or the next second's no folder has yet */
inline std::string SaveNameFree(const std::string& savesDir, long long unix, int kind)
{
    for (int k = 0; k < 600; ++k)
    {
        const std::string n = SaveNameAt(unix + k, kind);
        if (n.empty()) break;
        if (!FsThere(savesDir + "\\" + n) && !FsThere(savesDir + "\\" + n + kPartSuffix)) return n;
    }
    return std::string();
}
/* A save leaves the list at once (its folder becomes "<name>.part"); *part is what is still to be removed from the disk. */
inline int SaveUnlist(Fs* fs, const std::string& savesDir, const std::string& folder, std::string* part)
{
    *part = savesDir + "\\" + folder + kPartSuffix;
    if (!FsMove(fs, savesDir + "\\" + folder, *part)) return fs->FailLast("could not rename " + savesDir + "\\" + folder);
    return kFsOk;
}
/* A stage's mark goes last: what a removal that stopped has left is still known for one. */
inline bool TreeRemoved(const std::string& dir)
{
    std::vector<FsEntry> l;
    if (FsThere(dir + "\\" + kStageMark) && FsList(dir, &l))
        for (size_t i = 0; i < l.size(); ++i)
        {
            const std::string p = dir + "\\" + l[i].name;
            if (l[i].link) U8RemoveDirectory(p.c_str());
            else if (l[i].dir) upcopy::RemoveTree(p, 0);
            else if (worldkeep::Lower(l[i].name) != kStageMark) U8DeleteFile(p.c_str());
        }
    if (FsThere(dir + "\\" + kStageMark) && (!FsList(dir, &l) || l.size() > 1)) return false;   /* something is held: the mark stays with it */
    upcopy::RemoveTree(dir, 0);
    return !FsThere(dir);
}

/* ---- making a save ---- */
struct SaveJob
{
    std::string worldDir, savesDir, name, part; Notes notes;
    unsigned long long copied, linked, bytes, linkRefused; std::string unknown;
    std::vector<std::string> unflushed;   /* copies in part not yet on the disk for sure */
    unsigned long long toLink;            /* bytes listed and not taken yet */
    bool spareAsked;                      /* a link was refused, and the disk has room for copies of all that */
    bool noted;                           /* the notes file is written: only the folder's name is left */
    SaveJob() : copied(0ULL), linked(0ULL), bytes(0ULL), linkRefused(0ULL), toLink(0ULL), spareAsked(false), noted(false) {}
    std::string Dir() const { return savesDir + "\\" + name; }
};
inline void SaveDrop(SaveJob* j) { if (!j->part.empty()) upcopy::RemoveTree(j->part, 0); j->part.clear(); }
inline int SaveBegin(Fs* fs, SaveJob* j)   /* worldDir and notes (all but its counts) are set by the caller */
{
    j->savesDir = SavesDirFor(j->worldDir);
    const std::string top = SavesTopFor(j->worldDir);
    if (j->savesDir.empty()) return fs->Fail(kFsFailed, j->worldDir + " is not a full path");
    if (FsThere(top + "\\world.txt")) return fs->Fail(kFsFailed, top + " is a world itself: no save is put in it");
    if (!FsMakeDir(top) || !FsMakeDir(j->savesDir)) return fs->FailLast("could not make " + j->savesDir);
    j->name = SaveNameFree(j->savesDir, j->notes.atUnix, j->notes.kind);
    if (j->name.empty()) return fs->Fail(kFsNoName, "no free name in " + j->savesDir);
    const std::string part = j->savesDir + "\\" + j->name + kPartSuffix;
    if (!U8CreateDirectory(part.c_str(), 0)) return fs->FailLast("could not make " + part);
    j->part = part;
    return fs->Step("begun") ? kFsOk : kFsKilled;
}
inline int SaveOneCopy(Fs* fs, SaveJob* j, const std::string& from, const std::string& rel, bool* gone)
{
    const std::string to = j->part + "\\" + rel;
    unsigned long long n = 0ULL;
    const int r = FsCopy(fs, from, to, &n, gone);
    if (r != kFsOk) return r;
    ++j->copied; j->bytes += n; j->unflushed.push_back(to);
    return kFsOk;
}
inline BOOL FsLink(Fs* fs, const std::string& to, const std::string& from)
{
    return fs->link != 0 ? fs->link(to, from) : ::CreateHardLinkW(U8W(to.c_str()).c_str(), U8W(from.c_str()).c_str(), 0);
}
inline int SaveOneLink(Fs* fs, SaveJob* j, const std::string& from, const std::string& rel, unsigned long long size)
{
    if (FsLink(fs, j->part + "\\" + rel, from)) { ++j->linked; j->bytes += size; return kFsOk; }
    ++j->linkRefused;   /* a disk that has no hard links, or a file with as many as it can have */
    if (!j->spareAsked)
    {   /* what is listed must fit as copies; asked again once more is listed */
        if (!FsSpare(fs, j->savesDir, SpareWanted(j->toLink))) return fs->Fail(kFsDiskFull, "the disk has less than " + Num(SpareWanted(j->toLink) / (1024 * 1024)) + " MB free");
        j->spareAsked = true;
    }
    bool gone = false;
    return SaveOneCopy(fs, j, from, rel, &gone);
}
inline bool FsHalt(Fs* fs) { return fs->stop != 0 && ::InterlockedCompareExchange(fs->stop, 0, 0) != 0; }
/* The files the server's main thread writes, and the hosting game's. A file that is gone by the time it is copied is one the hosting game
   had just finished with: the save goes on without it. */
struct LinkRow { std::string rel; unsigned long long size; LinkRow() : size(0ULL) {} LinkRow(const std::string& r, unsigned long long s) : rel(r), size(s) {} };
inline int SaveSmall(Fs* fs, SaveJob* j, std::vector<LinkRow>* side)   /* side: the box records' side files, to be linked */
{
    std::vector<FsEntry> l;
    if (!FsList(j->worldDir, &l)) return fs->FailLast("could not list " + j->worldDir);
    for (size_t i = 0; i < l.size(); ++i)
    {
        const FileRule r = RuleOf(l[i].name, l[i].dir ? 1 : 0);
        if (r.take == kTakeUnknown || l[i].link) { j->unknown += (j->unknown.empty() ? "" : ", ") + l[i].name; continue; }
        if (l[i].dir) continue;
        const std::string from = j->worldDir + "\\" + l[i].name;
        int v = kFsOk;
        if (r.take == kTakeSide) side->push_back(LinkRow(l[i].name, l[i].size));
        else if (r.take == kTakeCopy)
        {
            bool gone = false;
            v = SaveOneCopy(fs, j, from, l[i].name, &gone);
            if (v != kFsOk && gone) v = kFsOk;
        }
        if (v != kFsOk) return v;
    }
    return fs->Step("small") ? kFsOk : kFsKilled;
}
/* The records and the players' own records, listed: nothing may write them until this returns. Their folders are made in the save. */
inline int ListOwnDir(Fs* fs, SaveJob* j, const std::string& rel, int depth, std::vector<LinkRow>* out)
{
    std::vector<FsEntry> l;
    if (!FsList(j->worldDir + "\\" + rel, &l)) return fs->FailLast("could not list " + j->worldDir + "\\" + rel);
    if (!FsMakeDir(j->part + "\\" + rel)) return fs->FailLast("could not make " + j->part + "\\" + rel);
    for (size_t i = 0; i < l.size(); ++i)
    {
        if (l[i].link) continue;
        const std::string sub = rel + "\\" + l[i].name;
        if (l[i].dir) { if (depth < 8) { const int v = ListOwnDir(fs, j, sub, depth + 1, out); if (v != kFsOk) return v; } continue; }
        if (OwnFileTaken(l[i].name)) out->push_back(LinkRow(sub, l[i].size));
    }
    return kFsOk;
}
inline int ListRecords(Fs* fs, SaveJob* j, std::vector<LinkRow>* out)
{
    std::vector<FsEntry> l;
    if (!FsList(j->worldDir, &l)) return fs->FailLast("could not list " + j->worldDir);
    for (size_t i = 0; i < l.size(); ++i)
    {
        if (l[i].link) continue;
        const FileRule r = RuleOf(l[i].name, l[i].dir ? 1 : 0);
        if (l[i].dir) { if (r.take == kTakeLink) { const int v = ListOwnDir(fs, j, l[i].name, 0, out); if (v != kFsOk) return v; } }
        else if (r.take == kTakeLink) out->push_back(LinkRow(l[i].name, l[i].size));
    }
    return kFsOk;
}
/* the notes file, then the folder's name; called again after a refusal of the name, it only tries the name again */
inline int SaveFinish(Fs* fs, SaveJob* j)
{
    if (!j->noted)
    {
        if (!fs->Step("flushed")) return kFsKilled;
        j->notes.files = j->copied + j->linked; j->notes.bytes = j->bytes;
        if (!upcopy::WriteAll(j->part + "\\" + kNotesFile, NotesFormat(j->notes), CREATE_NEW)) return fs->FailLast("could not write " + j->part + "\\" + kNotesFile);
        j->noted = true;
        if (!fs->Step("notes")) return kFsKilled;
    }
    if (!FsMove(fs, j->part, j->Dir())) return fs->FailLast("could not rename " + j->part);
    j->part.clear();
    return fs->Step("named") ? kFsOk : kFsKilled;
}

/* ---- the links, a few at a time, while the world goes on ---- */
struct FsLock
{
    CRITICAL_SECTION cs;
    FsLock() { ::InitializeCriticalSection(&cs); }
    ~FsLock() { ::DeleteCriticalSection(&cs); }
private:
    FsLock(const FsLock&); FsLock& operator=(const FsLock&);
};
struct FsLocked { FsLock& l; explicit FsLocked(FsLock& k) : l(k) { ::EnterCriticalSection(&l.cs); } ~FsLocked() { ::LeaveCriticalSection(&l.cs); }
private: FsLocked(const FsLocked&); FsLocked& operator=(const FsLocked&); };
inline long long FsUs()
{
    LARGE_INTEGER f, c;
    ::QueryPerformanceFrequency(&f); ::QueryPerformanceCounter(&c);
    return c.QuadPart / f.QuadPart * 1000000LL + c.QuadPart % f.QuadPart * 1000000LL / f.QuadPart;
}
enum SliceState { kSliceOff = 0, kSliceSide = 1 /* the side files are listed, the records not yet */, kSliceAll = 2, kSliceDone = 3 /* result says how it ended */ };
/* One save being made. fs, job and the list are used under the lock by whichever thread has work with them; result, fs and job are the
   main thread's again once state is kSliceDone. */
struct Slicer
{
    Fs* fs; SaveJob* job; FsLock lock;
    volatile LONG state;
    std::map<std::string, LinkRow> left;   /* listed and not linked yet: lower-case path below the world folder -> the file */
    int result;
    bool ended, allLinked; DWORD refusedAt;   /* refusedAt: when the folder's name was first refused (0 = not) */
    long long listUs, workUs, longestUs, touchUs, touchMaxUs; unsigned long long listed, touched;   /* longestUs: the longest one SliceRun or SliceRecords took */
    Slicer(Fs* f, SaveJob* j) : fs(f), job(j), state(kSliceOff) { Clear(); }
    void Clear()
    {
        left.clear(); result = kFsOk; ended = allLinked = false; refusedAt = 0;
        listUs = workUs = longestUs = touchUs = touchMaxUs = 0; listed = touched = 0ULL;
    }
    LONG State() { return ::InterlockedCompareExchange(&state, 0, 0); }
    void End(int r) { result = r; left.clear(); ended = true; }              /* under the lock, as the next two */
    void Publish() { if (ended) ::InterlockedExchange(&state, kSliceDone); }   /* last: the times are booked by then */
    void Book(long long us) { workUs += us; if (us > longestUs) longestUs = us; }
    void Add(const std::vector<LinkRow>& rows)
    {
        for (size_t i = 0; i < rows.size(); ++i) { left[worldkeep::Lower(rows[i].rel)] = rows[i]; job->toLink += rows[i].size; }
        listed += rows.size();
        job->spareAsked = false;
    }
private:
    Slicer(const Slicer&); Slicer& operator=(const Slicer&);
};
/* job.worldDir and job.notes (all but its counts) are set by the caller, the main thread. Not kFsOk: nothing is listed, and what is left
   of the folder is the caller's to remove (job.part). */
inline int SliceBegin(Slicer* s)
{
    FsLocked k(s->lock);
    s->Clear();
    ::InterlockedExchange(&s->state, kSliceOff);
    std::vector<LinkRow> side;
    int v = SaveBegin(s->fs, s->job);
    if (v == kFsOk) v = SaveSmall(s->fs, s->job, &side);
    if (v != kFsOk) return v;
    s->Add(side);
    ::InterlockedExchange(&s->state, kSliceSide);
    return kFsOk;
}
/* The thread that writes the records, between two of its writes. */
inline int SliceRecords(Slicer* s)
{
    if (s->State() != kSliceSide) return s->result;
    const long long t0 = FsUs();
    std::vector<LinkRow> rows;
    Fs own(*s->fs);   /* listed without the lock: only this thread writes records, and the main thread may have a side file to link meanwhile */
    const int v = ListRecords(&own, s->job, &rows);
    FsLocked k(s->lock);
    if (s->ended) return s->result;   /* that link failed */
    if (v != kFsOk) { s->fs->why = own.why; s->fs->err = own.err; s->End(v); s->Publish(); return v; }
    s->Add(rows);
    ::InterlockedExchange(&s->state, kSliceAll);
    s->listUs = FsUs() - t0; s->Book(s->listUs);
    return kFsOk;
}
inline bool SliceLinkOne(Slicer* s, std::map<std::string, LinkRow>::iterator at)   /* under the lock; false = the save has ended */
{
    const LinkRow r = at->second;
    s->left.erase(at);
    const int v = !s->fs->Step("link") ? (int)kFsKilled : SaveOneLink(s->fs, s->job, s->job->worldDir + "\\" + r.rel, r.rel, r.size);
    s->job->toLink -= r.size;
    if (v == kFsOk) return true;
    s->End(v);
    return false;
}
/* ANY THREAD, before the file or folder rel (a path below the world folder) is replaced, renamed or deleted. */
inline void SliceTouch(Slicer* s, const std::string& rel)
{
    LONG st = s->State();
    if (st != kSliceSide && st != kSliceAll) return;
    const long long t0 = FsUs();
    const std::string key = worldkeep::Lower(rel), below = key + "\\";
    FsLocked k(s->lock);
    if (s->ended) return;
    unsigned long long n = 0ULL;
    std::map<std::string, LinkRow>::iterator it = s->left.find(key);
    bool on = true;
    if (it != s->left.end()) { ++n; on = SliceLinkOne(s, it); }
    while (on && (it = s->left.lower_bound(below)) != s->left.end() && it->first.compare(0, below.size(), below) == 0) { ++n; on = SliceLinkOne(s, it); }
    if (n == 0) return;
    const long long us = FsUs() - t0;
    s->touched += n; s->touchUs += us;
    if (us > s->touchMaxUs) s->touchMaxUs = us;
    s->Publish();
}
const DWORD kNameRetryMs = 4000;
/* one file linked, one copy flushed, or the save finished; false = nothing to do now */
inline bool SliceStep(Slicer* s)
{
    FsLocked k(s->lock);
    const LONG st = s->State();
    if (s->ended || (st != kSliceSide && st != kSliceAll)) return false;
    if (FsHalt(s->fs)) { s->End(s->fs->Fail(kFsStopped, "the world is stopping")); return false; }
    if (!s->left.empty()) return SliceLinkOne(s, s->left.begin());
    if (st == kSliceSide) return false;
    if (!s->allLinked) { s->allLinked = true; if (!s->fs->Step("records")) { s->End(kFsKilled); return false; } }
    if (!s->job->unflushed.empty())
    {
        const std::string p = s->job->unflushed.back();
        s->job->unflushed.pop_back();
        if (FsFlush(s->fs, p)) return true;
        s->End(s->fs->FailLast("could not flush " + p));
        return false;
    }
    const DWORD usual = s->fs->retryMs;
    s->fs->retryMs = 0;
    const int v = SaveFinish(s->fs, s->job);
    s->fs->retryMs = usual;
    if (v == kFsLocked && s->job->noted)
    {   /* a virus scanner or the search indexer has a file of it open: the name is tried again, between other work */
        const DWORD now = ::GetTickCount();
        if (s->refusedAt == 0) s->refusedAt = now == 0 ? 1 : now;
        if (now - s->refusedAt < kNameRetryMs) { ::Sleep(10); return true; }
    }
    s->End(v);
    return false;
}
/* Works for about budgetUs, one file at least; true = there is more to do at once. */
inline bool SliceRun(Slicer* s, long long budgetUs)
{
    const LONG st = s->State();
    if (st != kSliceSide && st != kSliceAll) return false;
    const long long t0 = FsUs();
    bool more = true; long long us = 0;
    do { more = SliceStep(s); us = FsUs() - t0; } while (more && us < budgetUs);
    FsLocked k(s->lock);
    s->Book(us);
    s->Publish();
    return more;
}
inline int SaveWhole(Fs* fs, SaveJob* j)   /* all of it at once */
{
    Slicer s(fs, j);
    int v = SliceBegin(&s);
    if (v == kFsOk) v = SliceRecords(&s);
    if (v == kFsOk) { while (SliceRun(&s, 1000000LL)) {} v = s.result; }
    if (v != kFsOk && v != kFsKilled) SaveDrop(j);
    return v;
}
/* the notes of the world in worldDir as it is now; false = it has no id a save could be told by */
inline bool NotesFromWorld(const std::string& worldDir, const std::string& worldTxt, Notes* n)
{
    n->ids = WorldIdsOf(worldTxt);
    if (!coopworld::WorldTxtParse(worldTxt, &n->world, 0)) return false;
    return !n->ids.empty() && !worldDir.empty();
}

/* ---- the saves go along when the world is renamed ---- */
typedef std::vector<std::pair<std::string, std::string> > Moves;   /* {from, to}, in the order made */
inline bool SavesUnmove(Fs* fs, const Moves& m)
{
    bool ok = true;
    for (size_t i = m.size(); i-- > 0;)
    {
        const std::string::size_type cut = m[i].first.find_last_of('\\');
        FsMakeDir(m[i].first.substr(0, cut));   /* its folder, when the last save out of it took it away */
        if (!FsMove(fs, m[i].second, m[i].first)) ok = false;
    }
    return ok;
}
/* oldDir's saves to newDir: the folder renamed, or - newDir is there: another world had that name - each save moved into it. *made: what
   was moved, for SavesUnmove. A failure puts back what it had moved. */
inline int SavesMove(Fs* fs, const std::string& oldDir, const std::string& newDir, Moves* made)
{
    made->clear();
    if (worldkeep::Lower(oldDir) == worldkeep::Lower(newDir) || !FsDirThere(oldDir)) return kFsOk;
    if (!FsThere(newDir))
    {
        if (!FsMove(fs, oldDir, newDir)) return fs->FailLast("could not rename " + oldDir + " to " + newDir);
        made->push_back(std::make_pair(oldDir, newDir));
        return kFsOk;
    }
    std::vector<FsEntry> l;
    if (!FsList(oldDir, &l)) return fs->FailLast("could not list " + oldDir);
    for (size_t i = 0; i < l.size(); ++i)
    {
        int kind = kAuto; std::string t, to = l[i].name; Notes n;
        if (!l[i].dir || l[i].link || !FolderNameParse(l[i].name, &kind)) continue;
        if (FsThere(newDir + "\\" + to))
            to = SaveNameFree(newDir, FsReadText(oldDir + "\\" + l[i].name + "\\" + kNotesFile, &t) == 1 && NotesParse(t, &n) ? n.atUnix : (long long)std::time(0), kind);
        if (to.empty() || !FsMove(fs, oldDir + "\\" + l[i].name, newDir + "\\" + to))
        {
            const int v = fs->FailLast("could not move " + oldDir + "\\" + l[i].name + " to " + newDir);
            SavesUnmove(fs, *made);
            made->clear();
            return v;
        }
        made->push_back(std::make_pair(oldDir + "\\" + l[i].name, newDir + "\\" + to));
    }
    U8RemoveDirectory(oldDir.c_str());   /* empty now, but for what is no save */
    return kFsOk;
}

/* ---- loading a save ---- */
struct LoadJob
{
    std::string worldDir, folder, newId; unsigned int buildFormat;   /* set by the caller; folder: the save's name */
    std::string savesDir, stage, name, id, oldName, oldDir, oldTxt; Notes notes;
    unsigned long long fromSave, fromWorld, linked, linkRefused, bytes /* copied */, seqSeen; int newcomers, badLines; std::string skipped;
    LoadJob() : buildFormat(0), fromSave(0ULL), fromWorld(0ULL), linked(0ULL), linkRefused(0ULL), bytes(0ULL), seqSeen(0ULL), newcomers(0), badLines(0) {}
};
inline std::string ParentOf(const std::string& dir) { const std::string::size_type c = dir.find_last_of('\\'); return c == std::string::npos ? std::string() : dir.substr(0, c); }
inline std::string LeafOf(const std::string& dir) { const std::string::size_type c = dir.find_last_of('\\'); return c == std::string::npos ? dir : dir.substr(c + 1); }
/* the highest number any record or own record in the world folder holds: world.gen's seqHigh is raised only when a game's save ends */
inline int SeqSeenIn(Fs* fs, const std::string& worldDir, const std::vector<FsEntry>& l, unsigned long long* high)
{
    for (size_t i = 0; i < l.size(); ++i)
    {
        const std::string n = worldkeep::Lower(l[i].name);
        std::string t;
        if (l[i].dir || !worldkeep::EndsWith(n, ".meta")) continue;
        if (FsReadText(worldDir + "\\" + l[i].name, &t) < 0) return fs->FailLast("could not read " + worldDir + "\\" + l[i].name);
        const unsigned long long s = MetaSeqOf(t);
        if (s > *high) *high = s;
    }
    std::vector<FsEntry> own;
    const std::string od = worldDir + "\\own";
    if (!FsDirThere(od)) return kFsOk;
    if (!FsList(od, &own)) return fs->FailLast("could not list " + od);
    for (size_t i = 0; i < own.size(); ++i)
        for (int prev = 0; own[i].dir && !own[i].link && prev < 2; ++prev)
        {
            const std::string p = od + "\\" + own[i].name + "\\" + ownrecw::kServerIndex + (prev ? ".prev" : "");
            std::string t; std::map<std::string, ownrecw::Held> m;
            if (FsReadText(p, &t) < 0) return fs->FailLast("could not read " + p);
            if (ownrecw::ParseServerIndex(t, &m)) { const unsigned long long s = ownrecw::MaxReceipt(m); if (s > *high) *high = s; }
        }
    return kFsOk;
}
struct CopyRow { std::string from, rel; bool link; CopyRow() : link(false) {} };
inline int LoadListOwn(Fs* fs, const std::string& root, const std::string& rel, std::vector<CopyRow>* out, std::vector<std::string>* dirs, int depth)
{
    std::vector<FsEntry> l;
    if (!FsList(root + "\\" + rel, &l)) return fs->FailLast("could not list " + root + "\\" + rel);
    dirs->push_back(rel);
    for (size_t i = 0; i < l.size(); ++i)
    {
        if (l[i].link) continue;
        const std::string sub = rel + "\\" + l[i].name;
        if (l[i].dir) { if (depth < 8) { const int v = LoadListOwn(fs, root, sub, out, dirs, depth + 1); if (v != kFsOk) return v; } continue; }
        CopyRow r; r.from = root + "\\" + sub; r.rel = sub; r.link = OwnFileTaken(l[i].name); out->push_back(r);
    }
    return kFsOk;
}
/* ---- the stage: the folder beside the world folder a loaded world is made in ---- */
inline std::string StageName(const std::string& worldDir, unsigned int k) { return worldDir + kLoadingSuffix + (k < 2 ? std::string() : "-" + Num(k)); }
inline std::string StageMarkText(const std::string& worldDir) { return "v1\t" + worldkeep::Lower(LeafOf(worldDir)) + "\n"; }
/* 1 = dir was made by a load of the world in worldDir: it holds the mark that names that world, and its world.txt names it too or is not
   there yet (*txt = its text, "" = the stage is not whole). 2 = it holds nothing: a load that stopped before its mark, removed at once by
   StageEmptyGone. 0 = anything else, perhaps a world of that name. -1 = it could not be read just now. */
inline int StageIs(const std::string& dir, const std::string& worldDir, std::string* txt)
{
    txt->clear();
    const DWORD a = U8GetFileAttributes(dir.c_str());
    if (a == INVALID_FILE_ATTRIBUTES) { const DWORD e = ::GetLastError(); return (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND) ? 0 : -1; }
    if ((a & FILE_ATTRIBUTE_DIRECTORY) == 0 || (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0) return 0;
    std::string mark, name;
    const int m = FsReadText(dir + "\\" + kStageMark, &mark);
    if (m < 0) return -1;
    if (m == 0)
    {
        std::vector<FsEntry> l;
        if (!FsList(dir, &l)) return -1;
        for (size_t i = 0; i < l.size(); ++i) if (l[i].dir || worldkeep::Lower(l[i].name) != std::string(kStageMark) + ".tmp") return 0;
        return 2;
    }
    if (mark != StageMarkText(worldDir)) return 0;
    const int t = FsReadText(dir + "\\world.txt", txt);
    if (t < 0) return -1;
    if (t == 0) return 1;
    return (coopworld::WorldTxtParse(*txt, &name, 0) && coopworld::WorldFolderName(name) == worldkeep::Lower(LeafOf(worldDir))) ? 1 : 0;
}
/* Windows removes a folder only while it is empty: one that has become something meanwhile stays. */
inline bool StageEmptyGone(const std::string& dir) { U8DeleteFile((dir + "\\" + kStageMark + ".tmp").c_str()); return U8RemoveDirectory(dir.c_str()) != 0; }
/* What loads of this world have left is removed, all of it: LoadRepair must never find two stages. *stage: the first of the names that is
   free then; the others are something else's and stay. */
inline int StagePick(Fs* fs, const std::string& worldDir, std::string* stage)
{
    stage->clear();
    for (unsigned int k = 1; k <= kStageTries; ++k)
    {
        const std::string d = StageName(worldDir, k); std::string t;
        if (FsThere(d))
        {
            const int is = StageIs(d, worldDir, &t);
            if (is == 0) continue;
            if (is < 0 || !(is == 2 ? StageEmptyGone(d) : TreeRemoved(d))) return fs->FailLast("could not remove " + d + ", left by a load that did not finish");
        }
        if (stage->empty()) *stage = d;
    }
    return stage->empty() ? fs->Fail(kFsNoName, worldDir + kLoadingSuffix + " and the names after it are all something else's") : (int)kFsOk;
}
inline int LoadStageMake(Fs* fs, LoadJob* j)
{
    const std::string from = j->savesDir + "\\" + j->folder;
    std::vector<FsEntry> sl, wl;
    if (!FsList(from, &sl)) return fs->FailLast("could not list " + from);
    if (!FsList(j->worldDir, &wl)) return fs->FailLast("could not list " + j->worldDir);
    if (!U8CreateDirectory(j->stage.c_str(), 0)) return fs->FailLast("could not make " + j->stage);
    if (!fs->Step("stage made")) return kFsKilled;
    if (!FsWriteText(j->stage + "\\" + kStageMark, StageMarkText(j->worldDir))) return fs->FailLast("could not write " + j->stage + "\\" + kStageMark);
    if (!fs->Step("stage")) return kFsKilled;
    std::vector<CopyRow> rows; std::vector<std::string> dirs;
    unsigned long long total = 0ULL;
    for (size_t i = 0; i < sl.size(); ++i)
    {
        const FileRule r = RuleOf(sl[i].name, sl[i].dir ? 1 : 0);
        if (sl[i].link || worldkeep::Lower(sl[i].name) == kNotesFile) continue;
        if (r.from == kFromSave && sl[i].dir) { const int v = LoadListOwn(fs, from, sl[i].name, &rows, &dirs, 0); if (v != kFsOk) return v; }
        else if (r.from == kFromSave) { CopyRow c; c.from = from + "\\" + sl[i].name; c.rel = sl[i].name; c.link = TakeLinks(r.take); rows.push_back(c); }
        else if (r.take == kTakeUnknown) j->skipped += (j->skipped.empty() ? "" : ", ") + sl[i].name;
    }
    j->fromSave = rows.size();
    for (size_t i = 0; i < wl.size(); ++i)
        if (!wl[i].dir && RuleOf(wl[i].name, 0).from == kFromWorld) { CopyRow c; c.from = j->worldDir + "\\" + wl[i].name; c.rel = wl[i].name; rows.push_back(c); ++j->fromWorld; }
    total = rows.size();
    for (size_t i = 0; i < dirs.size(); ++i) if (!FsMakeDir(j->stage + "\\" + dirs[i])) return fs->FailLast("could not make " + j->stage + "\\" + dirs[i]);
    for (size_t i = 0; i < rows.size(); ++i)
    {
        if (FsHalt(fs)) return fs->Fail(kFsStopped, "asked to stop");
        if (fs->tick != 0 && (i & 63) == 0) fs->tick(i, total);
        if (rows[i].link && FsLink(fs, j->stage + "\\" + rows[i].rel, rows[i].from)) ++j->linked;
        else
        {
            if (rows[i].link && ++j->linkRefused == 1ULL && !FsSpare(fs, ParentOf(j->worldDir), SpareWanted(j->notes.bytes)))   /* no links here: the whole save must fit */
                return fs->Fail(kFsDiskFull, "the disk has less than " + Num(SpareWanted(j->notes.bytes) / (1024 * 1024)) + " MB free");
            unsigned long long n = 0ULL; bool gone = false;
            const int v = FsCopy(fs, rows[i].from, j->stage + "\\" + rows[i].rel, &n, &gone);
            if (v != kFsOk) return v;
            j->bytes += n;
            if (!FsFlush(fs, j->stage + "\\" + rows[i].rel)) return fs->FailLast("could not flush " + j->stage + "\\" + rows[i].rel);
        }
        if (i == rows.size() / 2 && !fs->Step("copying")) return kFsKilled;
    }
    if (!fs->Step("copied")) return kFsKilled;
    /* the files made from both */
    j->seqSeen = 0ULL;
    int v = SeqSeenIn(fs, j->worldDir, wl, &j->seqSeen);
    if (v != kFsOk) return v;
    const char* const both[] = { "slots.txt", "profiles.txt", "uid_seats.txt", "ground_seats.txt", "own_high.txt", "world.gen", kPlayedFile };
    for (size_t i = 0; i < sizeof(both) / sizeof(both[0]); ++i)
    {
        std::string now, saved, out; int bad = 0;
        const int rn = FsReadText(j->worldDir + "\\" + both[i], &now);
        if (rn < 0) return fs->FailLast("could not read " + j->worldDir + "\\" + both[i]);
        const int rs = FsReadText(from + "\\" + both[i], &saved);
        if (rs < 0) return fs->FailLast("could not read " + from + "\\" + both[i]);
        if (i == 0) out = MergeSlots(now, saved);
        else if (i == 1)
        {
            if (coopprof::RowsNewerLines(now) + coopprof::RowsNewerLines(saved) != 0) return fs->Fail(kFsUnreadable, "profiles.txt has lines of a newer version of the mod");
            out = MergeProfiles(now, saved, &j->newcomers);
        }
        else if (i == 2) out = MergeUidSeats(now, saved, &bad);
        else if (i == 3) out = MergeGroundSeats(now, saved, &bad);
        else if (i == 4) out = MergeOwnHighText(now, saved, &bad);
        else if (i == 5) { if (!MergeWorldGen(now, saved, j->seqSeen, &out)) return fs->Fail(kFsUnreadable, "world.gen cannot be read"); }
        else
        {
            out = PlayedFormat(PlayedHigh(SavesFound(j->savesDir)));   /* nobody was in the loaded world yet: its next autosave waits for an arrival */
        }
        j->badLines += bad;
        if (rn == 0 && rs == 0 && i < 5) continue;   /* neither world has it */
        if (!FsWriteText(j->stage + "\\" + both[i], out)) return fs->FailLast("could not write " + j->stage + "\\" + both[i]);
    }
    if (!fs->Step("merged")) return kFsKilled;
    /* world.txt last: a stage without it is not whole */
    std::string txt, oldId;
    const int t = coopworld::WorldTxtAfterWentBack(j->oldTxt, j->newId, j->notes.atUnix, &txt, &oldId);
    if (t != coopworld::kResetTxtOk) return fs->Fail(kFsUnreadable, std::string("a new world.txt could not be made (") + coopworld::ResetTxtVerdictName(t) + ")");
    if (!FsWriteText(j->stage + "\\world.txt", txt)) return fs->FailLast("could not write " + j->stage + "\\world.txt");
    return fs->Step("world.txt") ? kFsOk : kFsKilled;
}
/* The world is only read. Its lock is the caller's. On a failure the stage is removed. */
inline int LoadPrepare(Fs* fs, LoadJob* j)
{
    j->savesDir = SavesDirFor(j->worldDir);
    if (FsReadText(j->worldDir + "\\world.txt", &j->oldTxt) != 1 || !coopworld::WorldTxtParse(j->oldTxt, &j->name, 0) || !coopworld::WorldTxtParseId(j->oldTxt, &j->id, 0))
        return fs->Fail(kFsUnreadable, j->worldDir + "\\world.txt is missing or cannot be read");
    const std::vector<SaveRow> own = ListOf(SavesFound(j->savesDir), WorldIdsOf(j->oldTxt));
    size_t at = own.size();
    for (size_t i = 0; i < own.size(); ++i) if (worldkeep::Lower(own[i].folder) == worldkeep::Lower(j->folder)) at = i;
    if (at == own.size()) return fs->Fail(kFsNoSave, "'" + j->name + "' has no save '" + j->folder + "' in " + j->savesDir);
    j->folder = own[at].folder; j->notes = own[at].notes;
    if (j->notes.format > j->buildFormat)
        return fs->Fail(kFsUnreadable, "the save was made by a newer version of the mod (" + j->notes.mod + ", world format " + Num(j->notes.format) + "; this one reads up to " + Num(j->buildFormat) + ")");
    std::vector<FsEntry> beside; std::vector<std::string> names;
    if (!FsList(ParentOf(j->worldDir), &beside)) return fs->FailLast("could not list " + ParentOf(j->worldDir));
    for (size_t i = 0; i < beside.size(); ++i) names.push_back(beside[i].name);
    j->oldName = OldWorldPick(j->name, names);
    if (j->oldName.empty()) return fs->Fail(kFsNoName, "no name is free for the world as it is now");
    j->oldDir = ParentOf(j->worldDir) + "\\" + coopworld::WorldFolderName(j->oldName);
    const int p = StagePick(fs, j->worldDir, &j->stage);
    if (p != kFsOk) return p;
    unsigned long long copies = 0ULL;   /* what is not linked */
    std::vector<FsEntry> sl;
    if (!FsList(j->savesDir + "\\" + j->folder, &sl)) return fs->FailLast("could not list " + j->savesDir + "\\" + j->folder);
    for (size_t i = 0; i < sl.size(); ++i) if (!sl[i].dir && !TakeLinks(RuleOf(sl[i].name, 0).take)) copies += sl[i].size;
    if (!FsSpare(fs, ParentOf(j->worldDir), SpareWanted(copies))) return fs->Fail(kFsDiskFull, "the disk has less than " + Num(SpareWanted(copies) / (1024 * 1024)) + " MB free");
    if (!fs->Step("checked")) return kFsKilled;
    const int v = LoadStageMake(fs, j);
    if (v != kFsOk && v != kFsKilled) { const DWORD e = fs->err; TreeRemoved(j->stage); fs->err = e; }
    return v;
}
inline bool OldWorldNamed(const std::string& oldDir, const std::string& oldTxt, const std::string& oldName)
{
    const std::string t = coopworld::WorldTxtRenamed(oldTxt, oldName);
    return !t.empty() && FsWriteText(oldDir + "\\world.txt", t);
}
/* Nothing in the world folder may be open: the caller has closed the world lock and the log. kFsHalfway = the stage could not take the
   world's place and the world could not be put back; both are whole and LoadRepair finishes it. */
inline int LoadSwap(Fs* fs, LoadJob* j)
{
    if (!FsMove(fs, j->worldDir, j->oldDir)) { const int v = fs->FailLast("could not rename " + j->worldDir + " to " + j->oldDir); TreeRemoved(j->stage); return v; }
    if (!fs->Step("moved away")) return kFsKilled;
    if (!FsMove(fs, j->stage, j->worldDir))
    {
        const int v = fs->FailLast("could not rename " + j->stage + " to " + j->worldDir);
        if (!FsMove(fs, j->oldDir, j->worldDir)) return kFsHalfway;
        TreeRemoved(j->stage);
        return v;
    }
    if (!fs->Step("in place")) return kFsKilled;
    U8DeleteFile((j->worldDir + "\\" + kStageMark).c_str());   /* a world now; one that stays is removed by the next LoadRepair */
    if (!OldWorldNamed(j->oldDir, j->oldTxt, j->oldName)) fs->FailLast("could not write the new name into " + j->oldDir + "\\world.txt");   /* the next start does */
    return fs->Step("named") ? kFsOk : kFsKilled;
}
/* A LOAD THAT STOPPED: run before the world folder is opened, by the world server's start and by a load or a delete.
   *did says what was done ("" = nothing to do), *trash = folders of copies to remove. kFsOk = go on; kFsHalfway = the world's folder is
   missing and the loaded world, whole beside it, could not take its place, or something there could not be read: nothing was removed,
   and no new world may be made in that place. */
inline int LoadRepair(Fs* fs, const std::string& worldDir, std::string* did, std::vector<std::string>* trash)
{
    did->clear();
    const std::string parent = ParentOf(worldDir);
    const bool worldThere = FsThere(worldDir);
    std::string stage, loaded;
    for (unsigned int k = 1; k <= kStageTries; ++k)
    {
        const std::string d = StageName(worldDir, k); std::string t;
        const int is = StageIs(d, worldDir, &t);
        if (is < 0 && !worldThere) { fs->FailLast("could not read " + d); return kFsHalfway; }
        if (is == 2) StageEmptyGone(d);
        if (is != 1) continue;
        if (worldThere || t.empty()) trash->push_back(d);   /* copies only: the load stopped before it touched the world, or was undone */
        else if (stage.empty()) { stage = d; loaded = t; }
    }
    if (!worldThere && stage.empty()) return kFsOk;
    if (worldThere)
    {
        if (FsThere(worldDir + "\\" + kStageMark)) U8DeleteFile((worldDir + "\\" + kStageMark).c_str());
        std::vector<coopworld::WorldResetEntry> h;
        if (FsReadText(worldDir + "\\world.txt", &loaded) != 1 || !coopworld::WorldTxtParseHistory(loaded, &h) || h.empty() || !h[h.size() - 1].wentBack) return kFsOk;
    }
    std::string name; std::vector<FsEntry> l;
    if (!coopworld::WorldTxtParse(loaded, &name, 0)) return kFsOk;
    if (!FsList(parent, &l)) { if (worldThere) return kFsOk; fs->FailLast("could not list " + parent); return kFsHalfway; }
    std::string oldDir, oldTxt, unread;
    for (size_t i = 0; i < l.size(); ++i)
    {
        std::string t, called;
        if (!l[i].dir || l[i].link || OldWorldNameOfFolder(l[i].name, name).empty()) continue;
        const int r = FsReadText(parent + "\\" + l[i].name + "\\world.txt", &t);
        if (r < 0) { unread = parent + "\\" + l[i].name + "\\world.txt"; fs->FailLast("could not read " + unread); }
        if (r != 1 || !OldWorldIs(loaded, l[i].name, t)) continue;
        if (worldThere && (!coopworld::WorldTxtParse(t, &called, 0) || !coopworld::WorldNamesCollide(called, name))) continue;   /* it has its own name */
        oldDir = parent + "\\" + l[i].name; oldTxt = t;
    }
    if (oldDir.empty())
    {
        if (worldThere) return kFsOk;
        if (!unread.empty()) return kFsHalfway;   /* that one may be the world that was moved away */
        trash->push_back(stage);                  /* no world was moved away for it: a leftover of copies */
        return kFsOk;
    }
    if (!worldThere)
    {
        if (!FsMove(fs, stage, worldDir)) { fs->FailLast("could not rename " + stage + " to " + worldDir); return kFsHalfway; }
        *did = "the loaded world put in its place, ";
        if (!fs->Step("repaired")) return kFsKilled;
        U8DeleteFile((worldDir + "\\" + kStageMark).c_str());
    }
    const std::string oldName = OldWorldNameOfFolder(LeafOf(oldDir), name);
    *did += OldWorldNamed(oldDir, oldTxt, oldName) ? "the world as it was named '" + oldName + "'" : "the world as it was in " + oldDir + " could NOT be given its name (tried again at the next start)";
    return kFsOk;
}

}   /* namespace worldsave */
