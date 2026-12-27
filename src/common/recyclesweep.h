#pragma once
// THE CLEAN-UP OF <world>\recycle\ - removed records' files and deleted profiles' record folders leave the disk by the one rule of
// storegate.h RecyclePrune (older than the keep time, then the oldest until the rest fit in the keep size). A folder's age is the stamp
// in its name, its size the sum of the files in it. Compiled into the world server (src/coop-store/store_main.cpp) and the offline
// suite, which runs it on real folders.
//
// WHAT IT MAY REMOVE: only entries directly in recycle\. A file whose name RecycleName made; a folder whose name is RecycleName's form
// around OwnFolderName of a profile id (FolderStampOf) - so a folder a person put there, "2026_12_23_backup" too, is never touched.
// A link or mount point (a reparse point) is never followed and never removed, at the top or inside a folder; a folder that holds one
// stays with it. When recycle\ is itself a link, its folders are left alone.
//
// IN SMALL STEPS: Step does one thing (one listed entry, one file removed, one folder removed), so the caller can stop, hear a close or
// give way between any two files. What cannot be removed is counted (left), the first one kept for the caller's log line, and the rest
// goes on; the folder keeps its name, so a later pass takes up what is left of it.
// Windows calls through u8file.h (UTF-8 paths). C++03 (VS2010 v100).
#include "../coop-plugin/u8file.h"
#include <cstring>
#include <string>
#include <vector>
#include "storegate.h"
#include "ownrecwire.h"   /* ownrecw::ProfileFolderOk */

namespace recsweep {

/* the name part of a deleted profile's records folder in recycle\ (RecycleName puts the stamp before it) */
const char* const kOwnFolderPrefix = "own-";
inline std::string OwnFolderName(const std::string& profile) { return std::string(kOwnFolderPrefix) + profile; }

/* the moved-at seconds in a deleted profile's folder name; -1 = any other folder, never removed */
inline long long FolderStampOf(const std::string& name)
{
    const long long stamp = storegate::RecycleStampOf(name);
    if (stamp < 0) return -1;
    std::string::size_type at = 0;
    for (int part = 0; part < 3; ++part) at = name.find('_', at) + 1;   /* RecycleStampOf read all three */
    const std::string::size_type n = std::strlen(kOwnFolderPrefix);
    if (name.compare(at, n, kOwnFolderPrefix) != 0 || !ownrecw::ProfileFolderOk(name.substr(at + n))) return -1;
    return stamp;
}
/* a folder that is there and is no link or mount point */
inline bool PlainFolder(const std::string& path)
{
    const DWORD a = U8GetFileAttributes(path.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0 && (a & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
}

/* THE ENTRIES OF A FOLDER, one per Next. enter: a folder below is walked too, and each folder is answered as kSeenFolderEnd once
   everything in it has been. A link is answered as a link, never entered. */
enum { kSeenFile = 1, kSeenFolder = 2, kSeenFolderEnd = 3, kSeenLink = 4 };
struct Seen { int what; std::string path, name; long long bytes; Seen() : what(0), bytes(0) {} };
class Walk
{
public:
    Walk() {}
    ~Walk() { Close(); }
    void Open(const std::string& dir) { Close(); Push(dir); }
    void Close()
    {
        for (size_t i = 0; i < m_open.size(); ++i) if (m_open[i].h != INVALID_HANDLE_VALUE) ::FindClose(m_open[i].h);
        m_open.clear();
    }
    /* false = nothing is left */
    bool Next(bool enter, Seen* out)
    {
        while (!m_open.empty())
        {
            Level& l = m_open.back();
            if (enter && l.h == INVALID_HANDLE_VALUE && !PlainFolder(l.dir))   /* asked again right before it is listed */
            {
                out->what = kSeenLink; out->path = l.dir; out->name.clear(); out->bytes = 0; m_open.pop_back();
                return true;
            }
            U8FindData fd; bool got;
            if (l.h == INVALID_HANDLE_VALUE) { l.h = U8FindFirstFile((l.dir + "\\*").c_str(), &fd); got = l.h != INVALID_HANDLE_VALUE; }
            else got = U8FindNextFile(l.h, &fd) != 0;
            out->bytes = 0;
            if (!got)
            {
                out->what = kSeenFolderEnd; out->path = l.dir; out->name.clear();
                if (l.h != INVALID_HANDLE_VALUE) ::FindClose(l.h);   /* closed first: an open listing would hold the folder */
                m_open.pop_back();
                return true;
            }
            out->name = fd.cFileName;
            if (out->name == "." || out->name == "..") continue;
            out->path = l.dir + "\\" + out->name;
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) { out->what = kSeenLink; return true; }
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
            {
                if (enter) { Push(out->path); continue; }
                out->what = kSeenFolder; return true;
            }
            out->what = kSeenFile; out->bytes = ((long long)fd.nFileSizeHigh << 32) | (long long)fd.nFileSizeLow;
            return true;
        }
        return false;
    }
private:
    struct Level { std::string dir; HANDLE h; };
    void Push(const std::string& dir) { Level l; l.dir = dir; l.h = INVALID_HANDLE_VALUE; m_open.push_back(l); }
    std::vector<Level> m_open;
    Walk(const Walk&); Walk& operator=(const Walk&);
};

/* ONE PASS: recycle\ listed, each folder's files counted, what goes chosen, then removed oldest first. ONE THREAD. */
enum { kIdle = 0, kList = 1, kCount = 2, kRemove = 3 };
class Sweep
{
public:
    long long files, folders, inFolders;                      /* files in recycle\, deleted profiles' folders there, the files in those */
    long long removedFiles, removedFolders, removedInside;    /* removed by this pass; removedInside = files out of folders */
    long long links;                                          /* links met in recycle\ and in its counted folders */
    long long left; std::string leftPath; unsigned long leftErr;   /* chosen and still there: how many, the first one, Windows' error (0 = a link) */
    bool dirIsLink;                                           /* recycle\ is itself a link: its folders were left alone */

    Sweep() : m_phase(kIdle), m_now(0), m_keepSec(0), m_keepBytes(0), m_at(0), m_inFolder(false), m_kept(false), m_toRemove(0) { Zero(); }
    bool Busy() const { return m_phase != kIdle; }
    int Phase() const { return m_phase; }
    long long ToRemove() const { return m_toRemove; }   /* files and folders the kRemove part goes through */

    /* false = there is no recycle folder, nothing to do */
    bool Begin(const std::string& dir, long long now, long long keepSec, long long keepBytes)
    {
        End(); Zero();
        const DWORD a = U8GetFileAttributes(dir.c_str());
        if (a == INVALID_FILE_ATTRIBUTES || (a & FILE_ATTRIBUTE_DIRECTORY) == 0) return false;
        dirIsLink = (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
        m_dir = dir; m_now = now; m_keepSec = keepSec; m_keepBytes = keepBytes;
        m_walk.Open(dir); m_phase = kList;
        return true;
    }
    void Step()
    {
        if (m_phase == kList) StepList();
        else if (m_phase == kCount) StepCount();
        else if (m_phase == kRemove) StepRemove();
    }
private:
    struct Row { std::string name; bool folder; long long inside; };

    void Zero()
    {
        files = folders = inFolders = removedFiles = removedFolders = removedInside = links = left = 0;
        leftPath.clear(); leftErr = 0; dirIsLink = false; m_toRemove = 0;
    }
    void End()
    {
        m_walk.Close(); m_rows.clear(); m_entries.clear(); m_go.clear();
        m_at = 0; m_inFolder = false; m_kept = false; m_phase = kIdle;
    }
    void Left(const std::string& path, unsigned long err)
    {
        m_kept = true;
        if (left++ == 0) { leftPath = path; leftErr = err; }
    }
    /* the folder opened for a walk, asked again now that it is its turn: still there, still no link, and recycle\ neither */
    bool OpenFolder(const std::string& name)
    {
        const std::string path = m_dir + "\\" + name;
        if (!PlainFolder(m_dir) || !PlainFolder(path)) return false;
        m_walk.Open(path); m_inFolder = true; m_kept = false;
        return true;
    }
    void StepList()
    {
        Seen e;
        if (!m_walk.Next(false, &e) || e.what == kSeenFolderEnd) { m_walk.Close(); m_at = 0; NextToCount(); return; }
        if (e.what == kSeenLink) { ++links; return; }
        Row r; r.name = e.name; r.folder = e.what == kSeenFolder; r.inside = 0;
        storegate::RecycleEntry en; en.bytes = e.bytes;
        if (r.folder)
        {
            en.stamp = FolderStampOf(e.name);
            if (dirIsLink || en.stamp < 0) return;
            ++folders;
        }
        else { en.stamp = storegate::RecycleStampOf(e.name); ++files; }
        m_rows.push_back(r); m_entries.push_back(en);
    }
    void NextToCount()
    {
        while (m_at < m_rows.size() && !m_rows[m_at].folder) ++m_at;
        if (m_at < m_rows.size()) { m_phase = kCount; return; }
        m_go = storegate::RecyclePrune(m_entries, m_now, m_keepSec, m_keepBytes);
        for (size_t i = 0; i < m_go.size(); ++i) m_toRemove += 1 + m_rows[m_go[i]].inside;
        m_at = 0;
        if (m_go.empty()) End(); else m_phase = kRemove;
    }
    void StepCount()
    {
        Seen e;
        if (!m_inFolder) { if (OpenFolder(m_rows[m_at].name)) return; }
        else if (m_walk.Next(true, &e))
        {
            if (e.what == kSeenFile) { m_entries[m_at].bytes += e.bytes; ++m_rows[m_at].inside; ++inFolders; }
            else if (e.what == kSeenLink) ++links;
            return;
        }
        m_inFolder = false; ++m_at; NextToCount();
    }
    void StepRemove()
    {
        if (m_at >= m_go.size()) { End(); return; }
        const Row& r = m_rows[m_go[m_at]];
        if (!r.folder)
        {
            const std::string path = m_dir + "\\" + r.name;
            if (U8DeleteFile(path.c_str())) ++removedFiles;
            else { const DWORD err = ::GetLastError(); if (err != ERROR_FILE_NOT_FOUND) Left(path, err); }
            ++m_at; return;
        }
        if (!m_inFolder) { if (!OpenFolder(r.name)) ++m_at; return; }
        if (!PlainFolder(m_dir)) { m_walk.Close(); m_inFolder = false; ++m_at; return; }   /* recycle\ itself became a link: nothing below it is ours */
        Seen e;
        if (!m_walk.Next(true, &e)) { m_inFolder = false; ++m_at; return; }
        if (e.what == kSeenLink) Left(e.path, 0);
        else if (e.what == kSeenFile)
        {
            if (U8DeleteFile(e.path.c_str())) ++removedInside;
            else { const DWORD err = ::GetLastError(); if (err != ERROR_FILE_NOT_FOUND) Left(e.path, err); }
        }
        else if (U8RemoveDirectory(e.path.c_str())) { if (e.path.size() == m_dir.size() + 1 + r.name.size()) ++removedFolders; }   /* the folder itself, not one inside it */
        else { const DWORD err = ::GetLastError(); if (!m_kept) Left(e.path, err); }   /* not empty because of what was left in it: counted already */
    }

    int m_phase;
    std::string m_dir; long long m_now, m_keepSec, m_keepBytes;
    std::vector<Row> m_rows; std::vector<storegate::RecycleEntry> m_entries;   /* one each per entry taken */
    std::vector<size_t> m_go; size_t m_at;   /* m_at: into m_rows while counting, into m_go while removing */
    bool m_inFolder, m_kept;                 /* a folder's walk is open; something in it was left */
    long long m_toRemove;
    Walk m_walk;
    Sweep(const Sweep&); Sweep& operator=(const Sweep&);
};

}   /* namespace recsweep */
