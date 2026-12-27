/* launchmark.h - THE LAUNCH FILE: how a new start of the game proves that an earlier start of it on this computer has ended.
 *
 * Every start of the game makes <data folder>\launches\<32 hex>.lock under an id of its own and holds it open, shared with nobody, until
 * its process ends. Windows closes the file at any end of the process, a crash included. So a later start that can open the file with no
 * sharing knows that launch has ended; its greeting to the world server names this launch and the ended ones (joinstage.h HelloTail), and
 * the world server drops a connection an ended launch left behind instead of taking it for a second running game (areaclaim.h
 * DuplicateGameDecide).
 *
 * "ENDED" NEEDS BOTH: the file opened with no sharing, and the text in it names the very file it was read from (the disk's serial number and
 * the file's number on that disk). A file held by a running game, by a virus scanner, or that fails to open for any other reason is NOT
 * ENDED. A file that opens and names another file (a copied data folder: its launch may run on the computer it came from) is IGNORED.
 *
 * The file is made and held in one call (CREATE_NEW, no sharing) and written through that same handle, so no running launch's file can
 * ever be opened by another game. Only a disk of this computer is used (OnLocalDisk): Windows can lose a network file's hold while the game
 * that holds it runs on. A USB hard disk can count as one: pulled out and put back during play, it loses the hold too.
 *
 * Compiled by the plugin (config.cpp) and by the offline suite. Paths are UTF-8 (u8file.h). C++03 (VS2010 v100).
 */
#ifndef SW_LAUNCHMARK_H
#define SW_LAUNCHMARK_H

#include "../coop-plugin/u8file.h"   /* the Windows file calls with UTF-8 paths */
#include "joinstage.h"               /* LaunchIdOk, kLaunchEndedMax */
#include <cstdio>
#include <string>
#include <vector>

namespace launchmark {

const char* const kDirSub  = "launches";   /* under the data folder */
const char* const kFileExt = ".lock";
const size_t kKeep    = 8;     /* files of ended launches a start leaves behind (the newest) */
const size_t kListMax = 256;   /* files looked at in one pass: a greeting is sent on the main thread */

/* ---- the decisions ---- */
enum FileState { kNotEnded = 0, kEnded = 1, kIgnored = 2 };

struct FileNumber
{
    unsigned long volume, high, low;   /* BY_HANDLE_FILE_INFORMATION: the disk's serial number, the file's number on it */
    FileNumber() : volume(0), high(0), low(0) {}
};
struct Row
{
    std::string id;
    unsigned long long at;   /* the file's last write time: when its launch started */
    int state;               /* FileState */
    Row() : at(0), state(kNotEnded) {}
};

inline std::string FileName(const std::string& id) { return id + kFileExt; }
inline bool IdOfFileName(const std::string& name, std::string* id)
{
    const std::string i = name.substr(0, coopjoin::kLaunchIdLen);
    if (!coopjoin::LaunchIdOk(i) || name != FileName(i)) return false;
    *id = i;
    return true;
}
inline std::string FileText(const FileNumber& f)
{
    char b[48];
    std::sprintf(b, "%08lx-%08lx%08lx\r\n", f.volume, f.high, f.low);
    return std::string(b);
}
/* opened = the file opened with no sharing and was read whole; text = what it holds; f = the numbers of the file it was read from */
inline int StateOf(bool opened, const std::string& text, const FileNumber& f)
{
    if (!opened) return kNotEnded;
    return text == FileText(f) ? kEnded : kIgnored;
}
inline bool Newer(const Row& a, const Row& b) { return a.at != b.at ? a.at > b.at : a.id > b.id; }
inline void SortNewestFirst(std::vector<Row>* rows)
{
    for (size_t i = 1; i < rows->size(); ++i)
        for (size_t j = i; j > 0 && Newer((*rows)[j], (*rows)[j - 1]); --j) { const Row t = (*rows)[j - 1]; (*rows)[j - 1] = (*rows)[j]; (*rows)[j] = t; }
}
/* what a greeting names: the newest ended launches, as many as it carries */
inline std::vector<std::string> EndedNewest(std::vector<Row> rows)
{
    SortNewestFirst(&rows);
    std::vector<std::string> out;
    for (size_t i = 0; i < rows.size() && out.size() < coopjoin::kLaunchEndedMax; ++i) if (rows[i].state == kEnded) out.push_back(rows[i].id);
    return out;
}
/* what a start deletes: every ended launch's file past the kKeep newest, and the same for the ignored ones (counted apart, so copied files
   never push out an ended launch's own). A file that is not ended is never in it. */
inline std::vector<std::string> Surplus(std::vector<Row> rows)
{
    SortNewestFirst(&rows);
    std::vector<std::string> out;
    size_t ended = 0, ignored = 0;
    for (size_t i = 0; i < rows.size(); ++i)
        if ((rows[i].state == kEnded && ++ended > kKeep) || (rows[i].state == kIgnored && ++ignored > kKeep)) out.push_back(rows[i].id);
    return out;
}

/* ---- the files ---- */
inline bool NumberOf(HANDLE h, FileNumber* f)
{
    BY_HANDLE_FILE_INFORMATION bi;
    if (!::GetFileInformationByHandle(h, &bi)) return false;
    f->volume = bi.dwVolumeSerialNumber; f->high = bi.nFileIndexHigh; f->low = bi.nFileIndexLow;
    return true;
}
/* is the folder on a disk of this computer (not a network drive, not a removable one)? */
inline bool OnLocalDisk(const std::string& dir)
{
    wchar_t root[MAX_PATH + 1]; root[0] = 0;
    if (dir.empty() || !::GetVolumePathNameW(U8W(dir.c_str()).c_str(), root, MAX_PATH)) return false;
    const UINT t = ::GetDriveTypeW(root);
    return t == DRIVE_FIXED || t == DRIVE_RAMDISK;
}
/* this launch's file made in dir and held: *held stays open until the process ends. The handle is not handed to child processes (no
   security attributes), so the world server this game starts does not keep it open. false = nothing is held and no file is left. */
inline bool Hold(const std::string& dir, const std::string& id, HANDLE* held, std::string* why)
{
    const std::string path = dir + "\\" + FileName(id);
    char nb[32];
    const HANDLE h = U8CreateFile(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, 0, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) { std::sprintf(nb, "%lu", (unsigned long)::GetLastError()); *why = std::string("the file could not be made (Windows error ") + nb + ")"; return false; }
    FileNumber f;
    DWORD wrote = 0;
    const bool numbered = NumberOf(h, &f);
    const std::string text = FileText(f);
    if (!numbered || !::WriteFile(h, text.data(), (DWORD)text.size(), &wrote, 0) || wrote != (DWORD)text.size())
    {
        std::sprintf(nb, "%lu", (unsigned long)::GetLastError());
        *why = std::string(numbered ? "the file could not be written" : "Windows gave no number for the file") + " (Windows error " + nb + ")";
        ::CloseHandle(h);
        U8DeleteFile(path.c_str());
        return false;
    }
    *held = h;
    return true;
}
/* one file's state now. Read access with no sharing is refused while anybody holds the file. */
inline int StateAt(const std::string& path)
{
    const HANDLE h = U8CreateFile(path.c_str(), GENERIC_READ, 0, 0, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, 0);
    if (h == INVALID_HANDLE_VALUE) return kNotEnded;
    char b[64];
    DWORD got = 0;
    FileNumber f;
    const bool whole = ::ReadFile(h, b, (DWORD)sizeof b, &got, 0) != 0 && NumberOf(h, &f);
    ::CloseHandle(h);
    return StateOf(whole, std::string(b, whole ? (size_t)got : (size_t)0), f);
}
/* every launch file in dir but `own`, with its state now */
inline std::vector<Row> ListAt(const std::string& dir, const std::string& own)
{
    std::vector<Row> rows;
    U8FindData fd;
    const HANDLE h = U8FindFirstFile((dir + "\\*" + kFileExt).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return rows;
    do
    {
        Row r;
        if ((fd.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE)) != 0) continue;
        if (!IdOfFileName(fd.cFileName, &r.id) || r.id == own) continue;
        r.at = ((unsigned long long)fd.ftLastWriteTime.dwHighDateTime << 32) | (unsigned long long)fd.ftLastWriteTime.dwLowDateTime;
        r.state = StateAt(dir + "\\" + FileName(r.id));
        rows.push_back(r);
    }
    while (rows.size() < kListMax && U8FindNextFile(h, &fd));
    ::FindClose(h);
    return rows;
}
/* the start's clean-up: how many files were deleted. Windows refuses to delete a held file, whatever the list says. */
inline int CleanUp(const std::string& dir, const std::string& own)
{
    const std::vector<std::string> gone = Surplus(ListAt(dir, own));
    int n = 0;
    for (size_t i = 0; i < gone.size(); ++i) if (U8DeleteFile((dir + "\\" + FileName(gone[i])).c_str())) ++n;
    return n;
}

}   /* namespace launchmark */

#endif   /* SW_LAUNCHMARK_H */
