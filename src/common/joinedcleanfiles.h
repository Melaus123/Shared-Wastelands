#pragma once
/* THE CLEAN-UP OF JOINED WORLDS' DOWNLOADED COPIES - the half that touches files (joinedclean.h decides; store.cpp says when and logs).
   Kept apart from store.cpp so that the offline suite runs these very steps on a folder of its own. Every step names the joined
   folder and one name directly in it; a folder is never deleted by a path read from a file, and never with anything left in it. */
#include "../coop-plugin/u8file.h"
#include <string>
#include <vector>
#include <cstdio>
#include "joinedclean.h"
#include "permdelete.h"
#include "areastate.h"

namespace joinedclean {

/* one mirror folder as it was listed */
struct Copy
{
    std::string name, tail;
    int kind, stub, readable, alive;
    std::vector<std::string> files;       /* the marks last */
    std::vector<long long> sizes;
    long long bytes, pending, unread;     /* pending = own area saves not confirmed, unread = area states that did not read whole */
    std::string firstUnknown;
    unsigned long long print;             /* the listing's fingerprint: names, sizes, last-write times */
    int markThere, seenThere;             /* a file of that name is there, readable or not */
    CopyFacts own;
    Copy() : kind(kCopyOther), stub(0), readable(1), alive(0), bytes(0), pending(0), unread(0), print(0ULL), markThere(0), seenThere(0) {}
};
inline std::string PathIn(const std::string& dir, const std::string& name) { return dir + "\\" + name; }
inline std::string FullPath(const std::string& p)
{
    char full[MAX_PATH * 2];
    const DWORD got = U8GetFullPathName(p.c_str(), (DWORD)sizeof full, full, 0);
    return (got > 0 && got < (DWORD)sizeof full) ? std::string(full) : p;   /* not resolved: PathInside refuses a relative path */
}
inline bool RealDir(const std::string& p)
{
    const DWORD a = U8GetFileAttributes(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0 && (a & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
}
inline bool Gone(DWORD err) { return err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND; }
/* anything of that name; a name that cannot be asked counts as there */
inline bool There(const std::string& p) { return U8GetFileAttributes(p.c_str()) != INVALID_FILE_ATTRIBUTES || !Gone(::GetLastError()); }
/* a real folder, directly in the real folder `in` */
inline bool DirIn(const std::string& p, const std::string& in) { return RealDir(in) && RealDir(p) && swdel::PathDirectChild(FullPath(p), FullPath(in)); }
inline bool ReadText(const std::string& path, std::string* text)
{
    std::vector<char> b; int there = 0;
    if (!areastate::ReadAll(path, &b, &there) || there == 0) return false;
    text->assign(b.begin(), b.end());
    return true;
}
inline void ListCopy(const std::string& dir, Copy* c)
{
    std::string print;
    std::vector<std::string> marks; std::vector<long long> markSizes;
    bool others = false;
    U8FindData fd;
    HANDLE h = U8FindFirstFile(PathIn(dir, "*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) { c->readable = 0; return; }
    do
    {
        const std::string n = fd.cFileName;
        const int ek = swdel::EntryKindOf(n, (unsigned long)fd.dwFileAttributes);
        if (ek == swdel::kEntrySkip) continue;
        const int fk = ek == swdel::kEntryFile ? FileKindOf(n) : (int)kFileUnknown;
        const long long size = (long long)(((unsigned long long)fd.nFileSizeHigh << 32) | (unsigned long long)fd.nFileSizeLow);
        print += n + "\t" + mirrorkeep::I64Text(size) + "\t" + mirrorkeep::U64Text(((unsigned long long)fd.ftLastWriteTime.dwHighDateTime << 32) | (unsigned long long)fd.ftLastWriteTime.dwLowDateTime) + "\n";
        if (fk == kFileUnknown) { if (c->own.unknown++ == 0) c->firstUnknown = n; continue; }
        c->bytes += size;
        if (fk != kFileTable || size > kEmptyTableMax) others = true;
        if (fk == kFileMark || fk == kFileSeen) { (fk == kFileMark ? c->markThere : c->seenThere) = 1; marks.push_back(n); markSizes.push_back(size); continue; }
        c->files.push_back(n); c->sizes.push_back(size);
    } while (U8FindNextFile(h, &fd));
    if (::GetLastError() != ERROR_NO_MORE_FILES) c->readable = 0;
    ::FindClose(h);
    c->files.insert(c->files.end(), marks.begin(), marks.end());
    c->sizes.insert(c->sizes.end(), markSizes.begin(), markSizes.end());
    c->stub = (!others && c->own.unknown == 0) ? 1 : 0;   /* the empty table a clean-up left, or nothing at all */
    c->print = mirrorkeep::Fnv64(print);
}
/* the copy's age and what its play mark lists as unsent. idHash = the 16 hex of a kept copy, the digits of a process copy. */
inline void SignInto(const std::string& dir, const std::string& worldId, const std::string& idHash, Copy* c)
{
    std::string t; Mark m; unsigned long long seen = 0ULL;
    const int markOk = (c->markThere != 0 && ReadText(PathIn(dir, kMarkFile), &t) && MarkParse(t, worldId, idHash, &m)) ? 1 : 0;
    const int seenOk = (c->seenThere != 0 && ReadText(PathIn(dir, kSeenFile), &t) && SeenParse(t, worldId, idHash, &seen)) ? 1 : 0;
    c->own.sign = SignOf(c->markThere, markOk, m.stamp, seenOk, seen, &c->own.stamp);
    if (c->own.sign != kSignPlay) return;
    c->own.unsent += (long long)m.unsent.size();
    if (m.state == kMarkDown) c->own.linkDown = 1;
}
/* THE FIRST-SEEN MARK, made once: never where a mark of either kind is, never while a game has the copy open. false = none made. */
inline bool SeenWrite(const std::string& dir, const std::string& copyName, const std::string& worldId, const std::string& idHash, unsigned long long stamp)
{
    const std::string d = PathIn(dir, copyName), p = PathIn(d, kSeenFile);
    std::string t; DWORD err = 0; char b[32];
    if (!DirIn(d, dir) || There(PathIn(d, kMarkFile)) || There(p) || There(PathIn(d, mirrorkeep::kLockFile)) || !SeenFormat(worldId, idHash, stamp, &t)) return false;
    std::sprintf(b, ".%lu.tmp", (unsigned long)::GetCurrentProcessId());
    if (areastate::WriteWhole(p + b, std::vector<char>(t.begin(), t.end()), 1, &err) != areastate::kStepNone) return false;
    if (U8MoveFileEx((p + b).c_str(), p.c_str(), 0) != 0) return true;   /* no replace: a mark that came meanwhile stands */
    U8DeleteFile((p + b).c_str());
    return false;
}
/* the copy renamed; *gone = its new name. false = it stays as it was (a game has a file of it open, or the new name is taken). */
inline bool RenameAway(const std::string& dir, const std::string& name, std::string* gone, DWORD* err)
{
    *err = 0; *gone = GoneNameOf(name);
    if (gone->empty() || !DirIn(PathIn(dir, name), dir)) return false;
    if (U8MoveFileEx(PathIn(dir, name).c_str(), PathIn(dir, *gone).c_str(), 0) != 0) return true;
    *err = ::GetLastError();
    return false;
}
/* THE EMPTY RECORD TABLE under the kept copy's old name, with the old table's file time: it names the world and holds no record, and
   among two folders of one world the join picks the table written last - as it did before the clean-up. true = the renamed folder's
   files may be deleted: the table stands, or the copy never had one (a process copy has none to keep). Never over a table that is there. */
inline bool TableKeep(const std::string& dir, const std::string& worldId, const std::string& goneName, DWORD* err)
{
    std::string tail;
    *err = 0;
    if (CopyKindOf(goneName, &tail) != kCopyGone) return false;
    if (tail[0] != 'k') return true;
    WIN32_FILE_ATTRIBUTE_DATA old;
    if (!U8GetFileAttributesEx(PathIn(PathIn(dir, goneName), mirrorkeep::kTableFile).c_str(), GetFileExInfoStandard, &old))
    {   /* no old table: it had none, or it was deleted at an earlier start - after the new one was there */
        *err = ::GetLastError();
        return Gone(*err);
    }
    const std::string d = PathIn(dir, "mirror-" + tail), p = PathIn(d, mirrorkeep::kTableFile);
    if (There(p)) return true;
    if (There(PathIn(d, mirrorkeep::kLockFile))) return false;   /* a game is opening the world: it writes its own table */
    std::string text; long long refused = 0; char b[32];
    if (!mirrorkeep::TableFormat(worldId, tail.substr(1), std::vector<mirrorkeep::KeptRow>(), &text, &refused)) return false;
    if (!RealDir(d) && !U8CreateDirectory(d.c_str(), 0)) { *err = ::GetLastError(); return false; }
    std::sprintf(b, ".%lu.tmp", (unsigned long)::GetCurrentProcessId());
    const std::string tmp = p + b;
    if (areastate::WriteWhole(tmp, std::vector<char>(text.begin(), text.end()), 1, err) != areastate::kStepNone) return false;
    bool ok = false;
    HANDLE h = U8CreateFile(tmp.c_str(), FILE_WRITE_ATTRIBUTES, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h != INVALID_HANDLE_VALUE) { ok = ::SetFileTime(h, 0, 0, &old.ftLastWriteTime) != 0; if (!ok) *err = ::GetLastError(); ::CloseHandle(h); }
    else *err = ::GetLastError();
    if (ok && U8MoveFileEx(tmp.c_str(), p.c_str(), 0) == 0) { *err = ::GetLastError(); ok = false; }   /* no replace; the time goes with the file */
    if (!ok) U8DeleteFile(tmp.c_str());
    return ok || There(p);
}
/* ONE FILE of a renamed folder deleted; past the last one the folder itself, which fails while anything is left in it */
enum { kDelMore = 0, kDelDone = 1, kDelStopped = 2 };
inline int DeleteStep(const std::string& dir, const Copy& c, size_t* at, long long* bytes, std::string* failed, DWORD* err)
{
    const std::string d = PathIn(dir, c.name);
    *err = 0; *failed = d;
    if (CopyKindOf(c.name) != kCopyGone || !DirIn(d, dir)) return kDelStopped;
    if (*at >= c.files.size())
    {
        if (U8RemoveDirectory(d.c_str()) != 0) return kDelDone;
        *err = ::GetLastError();
        return kDelStopped;
    }
    const std::string p = PathIn(d, c.files[*at]);
    const DWORD a = U8GetFileAttributes(p.c_str());
    if (a == INVALID_FILE_ATTRIBUTES)
    {
        *err = ::GetLastError();
        if (Gone(*err)) { ++*at; return kDelMore; }   /* already gone */
        *failed = p; return kDelStopped;
    }
    if ((a & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0 || FileKindOf(c.files[*at]) == kFileUnknown) { *failed = p; return kDelStopped; }
    if (swdel::ClearReadOnlyFirst((unsigned long)a)) ::SetFileAttributesW(U8W(p.c_str()).c_str(), FILE_ATTRIBUTE_NORMAL);
    if (U8DeleteFile(p.c_str()) == 0) { *err = ::GetLastError(); *failed = p; return kDelStopped; }
    *bytes += c.sizes[*at]; ++*at;
    return kDelMore;
}

}   /* namespace joinedclean */
