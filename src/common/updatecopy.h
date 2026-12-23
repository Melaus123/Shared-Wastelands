#pragma once
// THE COPIER OF THE BACKUP BEFORE AN UPDATE, one for the game and the world server (what is taken, the words and the notes file are
// updatebackup.h's pure rules). Run copies every file the job's sources take into a new folder under backupsTop: the files are listed
// and summed, the free disk space is asked, the folders are made, then up to kWorkers threads copy one file each at a time. Each copy
// is flushed to the disk, read back and compared with its source, and the source is read again (size and CRC-32). A file another program
// holds for a moment (a virus scanner) is tried again for kRetryMs. All of it is made in "<name>.part": the notes file is written after
// every copy, then the folder gets its final name (or keeps the first one when Windows refuses the rename: it is whole either way). One failed file fails the attempt; a failed or stopped attempt removes its own folder.
// Windows calls through u8file.h (UTF-8 paths). C++03 (VS2010 v100).
#include "../coop-plugin/u8file.h"
#include <process.h>   /* _beginthreadex */
#include <set>
#include <string>
#include <vector>
#include "updatebackup.h"

namespace upcopy {

const int kWorkers = 8;   /* files copied at the same time, the calling thread's own among them; more were no faster */
const char* const kStoppedWhy = "the copy was abandoned";

struct Source { std::string top, path; int rule; Source() : rule(0) {} };   /* rule: 0 the world folder, 1 a records store, 2 a Kenshi save */
struct Job
{
    int side; std::string world, worldId, backupsTop, date, release;
    std::vector<std::string> profiles, mods;
    std::vector<Source> sources;
    unsigned int notesFormat; std::string formatOf;   /* the notes file's format line: the world folder's (host, server) or the records stores' (joiner) */
    int outcome; std::string folder, why;   /* folder: the final name */
    std::string part;   /* the folder while it is being made (upbackup::kPartExt); "" = none is there */
    unsigned long long bytes, need; long long files;
    std::vector<std::string> log;   /* step lines, read by the job's owner once Run has returned */
    /* read by other threads while the copy runs */
    volatile LONG stop;             /* set by any thread: the copy is abandoned at the next chunk */
    volatile LONG failed;           /* a file failed: every worker stops at its next chunk */
    volatile LONG progress;         /* a chunk, a listed file or a removed file done (the stall check) */
    volatile LONG totalsKnown;      /* 1 = totalBytes / totalFiles are set and the copying begins */
    volatile LONGLONG workBytes, filesDone, totalBytes, totalFiles;   /* workBytes: upbackup::UnitsOf */
    Job() : side(0), notesFormat(upbackup::kFormatBefore), formatOf("world folder"), outcome(-1), bytes(0), need(0), files(0), stop(0), failed(0), progress(0), totalsKnown(0),
            workBytes(0), filesDone(0), totalBytes(0), totalFiles(0) {}
};
inline LONG Flag(volatile LONG* f) { return ::InterlockedCompareExchange(f, 0, 0); }
inline unsigned long long Count(volatile LONGLONG* c) { return (unsigned long long)::InterlockedCompareExchange64(c, 0, 0); }
inline bool Halted(Job* job) { return Flag(&job->stop) != 0 || Flag(&job->failed) != 0; }
/* ANY THREAD: the work done and in all (upbackup::UnitsOf); false = the files are still being listed */
inline bool UnitsNow(Job* job, unsigned long long* done, unsigned long long* total)
{
    *done = 0ULL; *total = 0ULL;
    if (Flag(&job->totalsKnown) == 0) return false;
    *done = upbackup::UnitsOf(Count(&job->workBytes), Count(&job->filesDone));
    *total = upbackup::UnitsOf(3ULL * Count(&job->totalBytes), Count(&job->totalFiles));
    return true;
}

/* A SHORT LOCK IS WAITED OUT: a call refused because another program holds the file is made again each kRetryStepMs for up to kRetryMs,
   until the job is stopped. Without a job (job = 0) nothing is tried again. The waits move no count: the stall check sees them as they are. */
const unsigned int kRetryMs = 2000u, kRetryStepMs = 50u;
inline bool ErrorPasses(DWORD e) { return e == ERROR_SHARING_VIOLATION || e == ERROR_LOCK_VIOLATION || e == ERROR_ACCESS_DENIED; }
struct Again
{
    Job* job; DWORD began; bool first;
    explicit Again(Job* j) : job(j), began(0), first(true) {}
    /* e: the failed call's error. true = a wait has passed, make the call again */
    bool More(DWORD e)
    {
        if (job == 0 || !ErrorPasses(e) || Halted(job)) return false;
        const DWORD now = ::GetTickCount();
        if (first) { first = false; began = now; }
        else if ((DWORD)(now - began) >= kRetryMs) return false;
        ::Sleep(kRetryStepMs);
        return !Halted(job);
    }
};
/* Each: the Windows call, tried again as Again says; a failure's error is the last call's (GetLastError). */
inline HANDLE OpenTry(const std::string& path, DWORD access, DWORD share, DWORD disposition, Job* job)
{
    Again again(job);
    for (;;)
    {
        const HANDLE h = U8CreateFile(path.c_str(), access, share, 0, disposition, FILE_ATTRIBUTE_NORMAL, 0);
        if (h != INVALID_HANDLE_VALUE) return h;
        const DWORD e = ::GetLastError();
        if (!again.More(e)) { ::SetLastError(e); return h; }
    }
}
inline bool ReadTry(HANDLE h, void* to, DWORD want, DWORD* got, Job* job)
{
    Again again(job);
    for (;;)
    {
        *got = 0;
        if (::ReadFile(h, to, want, got, 0) != 0) return true;
        const DWORD e = ::GetLastError();
        if (!again.More(e)) { ::SetLastError(e); return false; }
    }
}
inline bool WriteTry(HANDLE h, const void* from, DWORD n, Job* job)
{
    Again again(job);
    for (;;)
    {
        DWORD put = 0;
        if (::WriteFile(h, from, n, &put, 0) != 0) return put == n;
        const DWORD e = ::GetLastError();
        if (put != 0 || !again.More(e)) { ::SetLastError(e); return false; }
    }
}
inline bool FlushTry(HANDLE h, Job* job)
{
    Again again(job);
    for (;;)
    {
        if (::FlushFileBuffers(h) != 0) return true;
        const DWORD e = ::GetLastError();
        if (!again.More(e)) { ::SetLastError(e); return false; }
    }
}
/* a file or a folder; nothing is replaced */
inline bool MoveTry(const std::string& from, const std::string& to, Job* job)
{
    Again again(job);
    for (;;)
    {
        if (U8MoveFileEx(from.c_str(), to.c_str(), MOVEFILE_WRITE_THROUGH) != 0) return true;
        const DWORD e = ::GetLastError();
        if (!again.More(e)) { ::SetLastError(e); return false; }
    }
}
inline bool MakeDirTry(const std::string& dir, Job* job)
{
    Again again(job);
    for (;;)
    {
        if (U8CreateDirectory(dir.c_str(), 0) != 0) return true;
        const DWORD e = ::GetLastError();
        if (!again.More(e)) { ::SetLastError(e); return false; }
    }
}

/* A file handle closed when it goes out of scope - also when an error is thrown past it (both files closed before a folder is removed). */
struct Handle
{
    HANDLE h;
    explicit Handle(HANDLE x) : h(x) {}
    ~Handle() { if (h != INVALID_HANDLE_VALUE) ::CloseHandle(h); }
    bool Ok() const { return h != INVALID_HANDLE_VALUE; }
    void Close() { if (h != INVALID_HANDLE_VALUE) ::CloseHandle(h); h = INVALID_HANDLE_VALUE; }
private:
    Handle(const Handle&); Handle& operator=(const Handle&);
};
inline std::string OsPath(const std::string& rel) { std::string o(rel); for (size_t i = 0; i < o.size(); ++i) if (o[i] == '/') o[i] = '\\'; return o; }
inline std::string Num(unsigned long long v) { return worldkeep::U64(v); }
inline bool ReadAll(const std::string& path, std::string* out, Job* job = 0)
{
    out->clear();
    Handle f(OpenTry(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING, job));
    if (!f.Ok()) return false;
    LARGE_INTEGER sz; sz.QuadPart = 0;
    if (::GetFileSizeEx(f.h, &sz) == 0 || sz.QuadPart < 0 || sz.QuadPart >= 0x40000000LL) return false;
    out->resize((size_t)sz.QuadPart);
    size_t at = 0;
    while (at < out->size())
    {
        DWORD got = 0;
        const DWORD want = (DWORD)((out->size() - at) > 0x100000u ? 0x100000u : (out->size() - at));
        if (!ReadTry(f.h, &(*out)[at], want, &got, job) || got == 0) return false;
        at += got;
    }
    return true;
}
/* disposition CREATE_NEW for a copy (the folder is new); CREATE_ALWAYS for a temp file renamed over a mark */
inline bool WriteAll(const std::string& path, const std::string& bytes, DWORD disposition, Job* job = 0)
{
    Handle f(OpenTry(path, GENERIC_WRITE, 0, disposition, job));
    if (!f.Ok()) return false;
    size_t at = 0;
    while (at < bytes.size())
    {
        const DWORD want = (DWORD)((bytes.size() - at) > 0x100000u ? 0x100000u : (bytes.size() - at));
        if (!WriteTry(f.h, bytes.data() + at, want, job)) return false;
        at += want;
    }
    return FlushTry(f.h, job);
}
inline bool WriteReplace(const std::string& path, const std::string& bytes)
{
    const std::string tmp = path + ".tmp";
    if (!WriteAll(tmp, bytes, CREATE_ALWAYS)) { U8DeleteFile(tmp.c_str()); return false; }
    if (U8MoveFileEx(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) return true;
    U8DeleteFile(tmp.c_str());
    return false;
}
/* The files below root that rule takes, as '/'-joined paths. A folder that is a link or mount point is not followed. false = a folder
   could not be listed to its end (a listing cut short is never taken for the whole). */
inline bool Walk(const std::string& root, const std::string& rel, int rule, std::vector<std::string>* out, Job* job = 0)
{
    const std::string dir = rel.empty() ? root : root + "\\" + OsPath(rel);
    U8FindData fd; HANDLE h;
    Again again(job);
    do { h = U8FindFirstFile((dir + "\\*").c_str(), &fd); } while (h == INVALID_HANDLE_VALUE && again.More(::GetLastError()));
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = true;
    do
    {
        const std::string name = fd.cFileName;
        if (name == "." || name == "..") continue;
        const bool isDir = (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        if (isDir && (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) continue;
        const std::string sub = rel.empty() ? name : rel + "/" + name;
        const int takes = rule == 0 ? upbackup::WorldTakes(sub, isDir ? 1 : 0) : rule == 1 ? upbackup::RecordsTakes(sub, isDir ? 1 : 0) : upbackup::SavesTakes(sub, isDir ? 1 : 0);
        if (takes == 0) continue;
        if (isDir) { if (!Walk(root, sub, rule, out, job)) { ok = false; break; } }
        else out->push_back(sub);
    } while (U8FindNextFile(h, &fd));
    if (ok && ::GetLastError() != ERROR_NO_MORE_FILES) ok = false;
    ::FindClose(h);
    return ok;
}
/* The folders rel needs below base, each made once (made: the ones already there). One thread, before the workers start. */
inline bool MakeDirsFor(const std::string& base, const std::string& rel, std::set<std::string>* made)
{
    const size_t last = rel.find_last_of('/');
    if (last == std::string::npos || made->count(rel.substr(0, last)) != 0) return true;
    size_t from = 0;
    for (;;)
    {
        const size_t cut = rel.find('/', from);
        if (cut == std::string::npos) return true;
        const std::string sub = rel.substr(0, cut), level = base + "\\" + OsPath(sub);
        if (made->count(sub) == 0)
        {
            if (U8GetFileAttributes(level.c_str()) == INVALID_FILE_ATTRIBUTES && !U8CreateDirectory(level.c_str(), 0)) return false;
            made->insert(sub);
        }
        from = cut + 1;
    }
}
/* 1 = the folder dir holds a world, not a new one's folder: format.txt gave a number (found; 0 = there is no format.txt), or a file of a
   played world is in it (upbackup::WorldPlayedFile). A folder that cannot be listed counts as a world: its copy then fails and says so. */
inline bool HoldsWorld(const std::string& dir, unsigned int found)
{
    if (found != 0) return true;
    U8FindData fd; HANDLE h = U8FindFirstFile((dir + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) { const DWORD e = ::GetLastError(); return e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND; }
    bool holds = false;
    do { if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 && upbackup::WorldPlayedFile(fd.cFileName) != 0) holds = true; } while (!holds && U8FindNextFile(h, &fd));
    if (!holds && ::GetLastError() != ERROR_NO_MORE_FILES) holds = true;
    ::FindClose(h);
    return holds;
}
/* Only a folder the copier made: every file and folder below it, then the folder. A link or mount point in it is removed itself, never
   what it leads to. stop (may be 0): raised, nothing more is removed. */
inline void RemoveTree(const std::string& dir, volatile LONG* progress, volatile LONG* stop = 0)
{
    U8FindData fd; HANDLE h = U8FindFirstFile((dir + "\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (stop != 0 && Flag(stop) != 0) break;
            const std::string name = fd.cFileName;
            if (name == "." || name == "..") continue;
            const std::string full = dir + "\\" + name;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) U8RemoveDirectory(full.c_str());
            else if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) RemoveTree(full, progress, stop);
            else U8DeleteFile(full.c_str());
            if (progress != 0) ::InterlockedIncrement(progress);
        } while (U8FindNextFile(h, &fd));
        ::FindClose(h);
    }
    U8RemoveDirectory(dir.c_str());
}
/* A chunk read or written: it counts as work and as a sign of life. */
inline void CountChunk(Job* job, DWORD n)
{
    ::InterlockedExchangeAdd64(&job->workBytes, (LONGLONG)n);
    ::InterlockedIncrement(&job->progress);
}
/* A file's size and CRC-32 read in fixed-size chunks (upbackup::kChunk) with a running CRC - never held whole. job: its counts move and
   its stop is heard at each chunk (0 = neither). */
inline bool FileCrc(const std::string& path, std::vector<char>* buf, unsigned long long* size, unsigned int* crc, Job* job)
{
    *size = 0; *crc = 0;
    Handle f(OpenTry(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING, job));
    if (!f.Ok()) return false;
    unsigned int c = upbackup::CrcBegin();
    for (;;)
    {
        if (job != 0 && Halted(job)) return false;
        DWORD got = 0;
        if (!ReadTry(f.h, &(*buf)[0], (DWORD)buf->size(), &got, job)) return false;
        if (got == 0) break;
        c = upbackup::CrcStep(c, &(*buf)[0], (size_t)got);
        *size += (unsigned long long)got;
        if (job != 0) CountChunk(job, got);
    }
    *crc = upbackup::CrcEnd(c);
    return true;
}
/* Copies src to dst a chunk at a time, keeping the source's CRC as it goes, then checks the copy read back and the source read again
   against that size and CRC (upbackup::CopyChecks). Stops when the job is abandoned or another file failed. */
inline bool CopyOne(Job* job, const std::string& src, const std::string& dst, std::vector<char>* buf, worldkeep::FileRow* row, std::string* why)
{
    unsigned int c = upbackup::CrcBegin();
    unsigned long long srcSize = 0;
    {
        Handle in(OpenTry(src, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, OPEN_EXISTING, job));
        if (!in.Ok()) { const DWORD e = ::GetLastError(); *why = "could not read " + src + " (Windows error " + Num(e) + ")"; return false; }
        Handle out(OpenTry(dst, GENERIC_WRITE, 0, CREATE_NEW, job));
        if (!out.Ok()) { const DWORD e = ::GetLastError(); *why = "could not write " + dst + " (Windows error " + Num(e) + ")"; return false; }
        for (;;)
        {
            if (Halted(job)) { *why = kStoppedWhy; return false; }
            DWORD got = 0;
            if (!ReadTry(in.h, &(*buf)[0], (DWORD)buf->size(), &got, job)) { *why = "could not read " + src; return false; }
            if (got == 0) break;
            c = upbackup::CrcStep(c, &(*buf)[0], (size_t)got);
            srcSize += (unsigned long long)got;
            if (!WriteTry(out.h, &(*buf)[0], got, job)) { const DWORD e = ::GetLastError(); *why = "could not write " + dst + " (Windows error " + Num(e) + ")"; return false; }
            CountChunk(job, got);
        }
        if (!FlushTry(out.h, job)) { *why = "could not flush " + dst; return false; }
    }
    const unsigned int srcCrc = upbackup::CrcEnd(c);
    unsigned long long copySize = 0, againSize = 0;
    unsigned int copyCrc = 0, againCrc = 0;
    if (!FileCrc(dst, buf, &copySize, &copyCrc, job)) { *why = Halted(job) ? std::string(kStoppedWhy) : "could not read back " + dst; return false; }
    if (!FileCrc(src, buf, &againSize, &againCrc, job)) { *why = Halted(job) ? std::string(kStoppedWhy) : "could not read " + src + " again"; return false; }
    if (!upbackup::CopyChecks(srcSize, srcCrc, copySize, copyCrc, againSize, againCrc))
    { *why = copySize != srcSize || copyCrc != srcCrc ? "the copy " + dst + " does not match its source" : src + " changed while it was copied"; return false; }
    row->size = srcSize; row->crc = srcCrc;
    return true;
}

/* ---- the workers ---- */
/* What the workers share: each takes the next row's number and writes that row alone. The first failure's reason is kept. */
struct Pool
{
    Job* job; const std::vector<std::string>* src; std::vector<worldkeep::FileRow>* rows;
    volatile LONG next;
    CRITICAL_SECTION cs; std::string why;
    Pool(Job* j, const std::vector<std::string>* s, std::vector<worldkeep::FileRow>* r) : job(j), src(s), rows(r), next(-1) { ::InitializeCriticalSection(&cs); }
    ~Pool() { ::DeleteCriticalSection(&cs); }
    void Fail(const char* what, const std::string* text)
    {
        ::EnterCriticalSection(&cs);
        if (Flag(&job->failed) == 0) { try { if (text != 0) why = *text; else why = what; } catch (...) {} ::InterlockedExchange(&job->failed, 1); }
        ::LeaveCriticalSection(&cs);
    }
private:
    Pool(const Pool&); Pool& operator=(const Pool&);
};
/* One worker: the next file until none is left, the job is stopped or a file failed. Nothing is thrown out of it. */
inline void Work(Pool* p)
{
    try
    {
        std::vector<char> buf(upbackup::kChunk);
        std::string why;
        for (;;)
        {
            if (Halted(p->job)) return;
            const LONG i = ::InterlockedIncrement(&p->next);
            if ((size_t)i >= p->rows->size()) return;
            worldkeep::FileRow& row = (*p->rows)[(size_t)i];
            if (!CopyOne(p->job, (*p->src)[(size_t)i], p->job->part + "\\" + OsPath(row.path), &buf, &row, &why)) { p->Fail(0, &why); return; }
            ::InterlockedExchangeAdd64(&p->job->filesDone, 1);
        }
    }
    catch (...) { p->Fail("the backup stopped on an unexpected error", 0); }
}
inline unsigned __stdcall WorkMain(void* arg) { Work((Pool*)arg); return 0; }
/* Every row copied: kWorkers - 1 threads and this one (fewer when Windows gives no more threads). False = *why. */
inline bool CopyRows(Job* job, const std::vector<std::string>& src, std::vector<worldkeep::FileRow>* rows, std::string* why)
{
    Pool pool(job, &src, rows);
    HANDLE t[kWorkers]; DWORD made = 0;
    for (int k = 1; k < kWorkers && (size_t)k < rows->size(); ++k)
    {
        const uintptr_t h = _beginthreadex(NULL, 0, &WorkMain, &pool, 0, NULL);
        if (h == 0) break;
        t[made++] = (HANDLE)h;
    }
    Work(&pool);
    if (made != 0) ::WaitForMultipleObjects(made, t, TRUE, INFINITE);
    for (DWORD k = 0; k < made; ++k) ::CloseHandle(t[k]);
    if (Flag(&job->stop) != 0) { *why = kStoppedWhy; return false; }   /* first: a wait cut short by the stop leaves a file's own error */
    if (Flag(&job->failed) != 0) { *why = pool.why; return false; }
    return true;
}

/* What an earlier attempt for this world left when its process ended in the middle: a folder of exactly the unfinished name (upbackup::
   PartOf), no link, with no notes file in it, and made by no attempt that still runs (that one holds its folder open, Attempt). */
inline void RemoveLeftovers(Job* job)
{
    std::vector<std::string> found;
    U8FindData fd; HANDLE h = U8FindFirstFile((job->backupsTop + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do
    {
        if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 && (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0 && upbackup::PartOf(fd.cFileName, job->world, job->side)) found.push_back(fd.cFileName);
    } while (U8FindNextFile(h, &fd));
    ::FindClose(h);
    for (size_t i = 0; i < found.size() && Flag(&job->stop) == 0; ++i)
    {
        const std::string dir = job->backupsTop + "\\" + found[i];
        if (U8GetFileAttributes((dir + "\\" + upbackup::kNotesFile).c_str()) != INVALID_FILE_ATTRIBUTES || ::GetLastError() != ERROR_FILE_NOT_FOUND) continue;
        {
            Handle mine(U8CreateFile(dir.c_str(), DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0));
            if (!mine.Ok()) continue;
        }
        RemoveTree(dir, &job->progress, &job->stop);
        job->log.push_back("update backup: " + dir + ", left unfinished by an earlier attempt, was removed");
    }
}
/* The attempt itself: job->outcome made, skipped for space or failed. */
inline void Attempt(Job* job)
{
    std::vector<std::string> srcPaths;
    std::vector<worldkeep::FileRow> rows;
    bool ok = true;
    Handle held(INVALID_HANDLE_VALUE);   /* the unfinished folder, open while it is made: no other attempt takes it for a leftover */
    RemoveLeftovers(job);
    for (size_t i = 0; i < job->sources.size() && ok; ++i)
    {
        std::vector<std::string> rels;
        if (!Walk(job->sources[i].path, std::string(), job->sources[i].rule, &rels, job)) { ok = false; job->why = "could not list " + job->sources[i].path; break; }
        for (size_t k = 0; k < rels.size(); ++k)
        {
            if (Flag(&job->stop) != 0) { ok = false; job->why = kStoppedWhy; break; }
            worldkeep::FileRow r; r.path = job->sources[i].top + "/" + rels[k];
            const std::string full = job->sources[i].path + "\\" + OsPath(rels[k]);
            WIN32_FILE_ATTRIBUTE_DATA fa;
            Again again(job); BOOL sized;
            do { sized = U8GetFileAttributesEx(full.c_str(), GetFileExInfoStandard, &fa); } while (sized == 0 && again.More(::GetLastError()));
            if (sized == 0) { ok = false; job->why = "could not read the size of " + full; break; }
            r.size = ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
            if (!worldkeep::ExportPathOk(r.path)) { ok = false; job->why = "the path " + r.path + " is too long or not a plain path"; break; }
            job->need += r.size;
            rows.push_back(r); srcPaths.push_back(full);
            ::InterlockedIncrement(&job->progress);
        }
    }
    job->log.push_back("update backup: " + Num(rows.size()) + " file(s), " + Num(job->need) + " bytes, from " + Num(job->sources.size()) + " folder(s)");
    if (ok)
    {
        ULARGE_INTEGER avail; avail.QuadPart = 0;
        const bool known = ::GetDiskFreeSpaceExW(U8W(job->backupsTop.substr(0, job->backupsTop.find_last_of('\\')).c_str()).c_str(), &avail, 0, 0) != 0;
        job->log.push_back("update backup: free disk space " + (known ? Num(avail.QuadPart) + " bytes" : std::string("could not be read")));
        if (!upbackup::SpaceEnough(job->need, known, (unsigned long long)avail.QuadPart)) { job->outcome = upbackup::kSkippedSpace; ok = false; }
    }
    if (ok)
    {
        if (U8GetFileAttributes(job->backupsTop.c_str()) == INVALID_FILE_ATTRIBUTES) U8CreateDirectory(job->backupsTop.c_str(), 0);
        for (int n = 1; n <= upbackup::kFolderTries && job->folder.empty(); ++n)
        {
            const std::string tryDir = job->backupsTop + "\\" + upbackup::FolderName(job->world, job->side, job->date, n), tryPart = tryDir + upbackup::kPartExt;
            if (U8GetFileAttributes(tryDir.c_str()) != INVALID_FILE_ATTRIBUTES) continue;
            if (MakeDirTry(tryPart, job)) { job->part = tryPart; job->folder = tryDir; }
            else if (::GetLastError() != ERROR_ALREADY_EXISTS) break;
        }
        if (!job->part.empty()) held.h = U8CreateFile(job->part.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0);
        if (job->folder.empty()) { ok = false; job->why = "could not make a folder in " + job->backupsTop; }
        else job->log.push_back("update backup: copying into " + job->folder + ", up to " + Num(kWorkers) + " files at a time (its name ends in " + upbackup::kPartExt + " until it is whole)");
    }
    {
        std::set<std::string> made;
        for (size_t i = 0; ok && i < rows.size(); ++i)
        {
            if (Flag(&job->stop) != 0) { ok = false; job->why = kStoppedWhy; }
            else if (!MakeDirsFor(job->part, rows[i].path, &made)) { ok = false; job->why = "could not make the folders for " + rows[i].path; }
        }
    }
    if (ok)
    {
        ::InterlockedExchange64(&job->totalBytes, (LONGLONG)job->need);
        ::InterlockedExchange64(&job->totalFiles, (LONGLONG)rows.size());
        ::InterlockedExchange(&job->totalsKnown, 1);
        ok = CopyRows(job, srcPaths, &rows, &job->why);
        job->files = (long long)Count(&job->filesDone);
    }
    if (ok)
    {
        for (size_t i = 0; i < rows.size(); ++i) job->bytes += rows[i].size;
        upbackup::Notes notes;
        notes.release = job->release; notes.format = job->notesFormat; notes.formatOf = job->formatOf; notes.world = job->world; notes.worldId = job->worldId; notes.side = job->side;
        notes.profiles = job->profiles; notes.mods = job->mods; notes.rows = rows;
        for (size_t i = 0; i < job->sources.size(); ++i) { upbackup::From fr; fr.top = job->sources[i].top; fr.path = job->sources[i].path; notes.from.push_back(fr); }
        const std::string text = upbackup::NotesFormat(notes), notesPath = job->part + "\\" + upbackup::kNotesFile;
        std::string back;
        if (!WriteAll(notesPath + ".tmp", text, CREATE_NEW, job) || !ReadAll(notesPath + ".tmp", &back, job) || back != text || !MoveTry(notesPath + ".tmp", notesPath, job))
        { ok = false; job->why = Halted(job) ? std::string(kStoppedWhy) : "could not write the notes file " + notesPath; }
    }
    held.Close();   /* an open folder cannot be renamed or removed */
    if (ok)   /* the very last step: whole, the folder gets its final name */
    {
        if (MoveTry(job->part, job->folder, job)) job->part.clear();
        else if (Halted(job)) { ok = false; job->why = kStoppedWhy; }
        else   /* another program holds the folder: the copy is whole (its notes file is in it), so it stays and counts under the name it has */
        {
            const DWORD e = ::GetLastError();
            job->log.push_back("update backup: " + job->part + " keeps this name (Windows error " + Num(e) + " at the rename to " + job->folder + "); it is whole");
            job->folder = job->part; job->part.clear();
        }
    }
    if (ok) job->outcome = upbackup::kMade;
    else if (job->outcome != upbackup::kSkippedSpace)
    {
        job->outcome = upbackup::kFailed;
        if (!job->part.empty()) { RemoveTree(job->part, &job->progress); job->log.push_back("update backup: the partial folder " + job->part + " was removed"); }
    }
}
/* The attempt, caught whole: anything thrown is a failed attempt (its files already closed, its folder removed). Nothing is thrown. */
inline void Run(Job* job)
{
    try { Attempt(job); }
    catch (...)
    {
        job->outcome = upbackup::kFailed;
        try { job->why = "the backup stopped on an unexpected error"; } catch (...) {}
        try { if (!job->part.empty()) RemoveTree(job->part, &job->progress); } catch (...) {}
    }
}
/* today, as the backup folder's name says it */
inline std::string Today()
{
    SYSTEMTIME st; ::GetLocalTime(&st);
    return upbackup::DateText((int)st.wYear, (int)st.wMonth, (int)st.wDay);
}

}   /* namespace upcopy */
