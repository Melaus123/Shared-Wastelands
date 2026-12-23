#pragma once
// THE ONE-TIME BACKUP BEFORE AN UPDATE (T-1584, owner decisions 2059, 2066, 2072; one attempt only - owner ruling 2026-12-09).
// The first time this release opens a world whose world-folder format number is below this build's (HostDue), the game (at HOST and at a joiner's
// first join) or the world server itself (a world started without the game's HOST press) copies what that world
// needs on this computer into <data folder>\backups\<world> before update <date> (host: the world server's folder, the host's
// records stores for that world and that world's Kenshi saves; joiner: their records stores for that world and their Kenshi saves
// for it; world server: the world folder alone), checks every copy against its source by size and CRC-32, and writes the notes file LAST - a backup folder without it
// is known incomplete. Play is never blocked: short disk space or a failed copy opens the world anyway. Whatever the outcome, the
// world is marked done (host: format.txt raised from kFormatBefore to this build's number - an older number is left to the world server, HostRaises; joiner: kMarkFile in each of their records stores for that
// world), so the attempt is made once (MarkAfter).
//
// The copying itself is updatecopy.h, one copier for the game and the world server.
// Same charter as worldkeep.h: pure rules - no file is opened, no global read, no Windows header. C++03 (VS2010 v100).
#include <cstdio>
#include <string>
#include <vector>
#include "diskformat.h"   /* kWorldFolderFormat: a world below it is copied before it is updated */
#include "startprogress.h"   /* kFile: the world server writes it into the world folder while the copy runs */
#include "worldkeep.h"   /* FileRow, the manifest row format, ExportPathOk, SplitTabs, ParseU64, ParseHex8, ManifestVerify, Lower, EndsWith */

namespace upbackup {

const char* const kBackupsSub = "backups";                         /* beside worlds\ and players\ in the data folder */
const char* const kNotesFile  = "backup-notes.txt";                /* written last */
const char* const kNotesKind  = "shared-wastelands-update-backup";
const char* const kMarkFile   = "update-backup-4.txt";             /* in a records store: the release that moves worlds to format 4 has made its one attempt (the name says the format it marks) */
const unsigned int kFormatBefore = 3;                              /* the one format number the game itself raises after its copy (HostRaises) */

/* kSideServer: made by the world server at its own start - the world folder alone, no records stores and no Kenshi saves */
enum Side { kSideHost = 0, kSideJoiner = 1, kSideServer = 2 };
inline const char* SideName(int side) { return side == kSideJoiner ? "joiner" : side == kSideServer ? "server" : "host"; }
/* A HOST press's own copy, the world folder with it, is the host's; a copy of a player's own stores and saves alone is worded as a
   joiner's, the host's too (their world folder was copied by the world server). */
inline int SideForRole(bool hosting) { return hosting ? kSideHost : kSideJoiner; }

/* The tops inside a backup folder: world\ (the host's world server folder), records\<store>\ and saves\<save folder>\. */
const char* const kTopWorld   = "world";
const char* const kTopRecords = "records";
const char* const kTopSaves   = "saves";

/* ---- what is taken ---- */
/* The world server's folder: everything but the world lock, the start-up progress file, logs, temp files, the recycle folder, the repair copies, checkpoint
   folders, a dead process's mirror-* folder and any half-made ".part" folder - and the secrets worldkeep::ExportTakes leaves out at
   the top (host.key, auth.txt, admin-auth.txt, owner-proven.txt; owner-written anew, a copy would only carry an old key away).
   rules.txt is kept. rel is '/'-joined below the world folder. */
inline int WorldTakes(const std::string& rel, int isDir)
{
    const std::string l = worldkeep::Lower(rel);
    const bool top = l.find('/') == std::string::npos;
    if (isDir)
    {
        if (worldkeep::EndsWith(l, ".part")) return 0;
        if (top && (l == "recycle" || l == "repair" || l == "checkpoint" || l.compare(0, 7, "mirror-") == 0)) return 0;
        return 1;
    }
    if (top && (l == "server.lock" || l == startprog::kFile || l == "host.key" || l == "auth.txt" || l == "admin-auth.txt" || l == "owner-proven.txt")) return 0;
    if (worldkeep::EndsWith(l, ".log") || worldkeep::EndsWith(l, ".tmp")) return 0;
    return 1;
}
/* A records store: everything but its checkpoint folder, logs, temp files and the mark. */
inline int RecordsTakes(const std::string& rel, int isDir)
{
    const std::string l = worldkeep::Lower(rel);
    const bool top = l.find('/') == std::string::npos;
    if (isDir) return (top && l == "checkpoint") || worldkeep::EndsWith(l, ".part") ? 0 : 1;
    if (top && l == kMarkFile) return 0;
    if (worldkeep::EndsWith(l, ".log") || worldkeep::EndsWith(l, ".tmp")) return 0;
    return 1;
}
/* A Kenshi save folder: every file but temp files. */
inline int SavesTakes(const std::string& rel, int isDir)
{
    if (isDir) return 1;
    return worldkeep::EndsWith(worldkeep::Lower(rel), ".tmp") ? 0 : 1;
}

/* ---- when ---- */
/* The game's HOST press and the world server: the folder holds a world and its format number is below this build's. found = 0 is a
   missing format.txt - a world made before the numbers, or a new one: holdsWorld tells them apart. A newer number is refused before this. */
inline bool HostDue(bool holdsWorld, unsigned int found) { return holdsWorld && found < swformat::kWorldFolderFormat; }
/* 1 = a file of this name in the world folder itself is one only a played world has: the players' lists and the records. A new world
   holds world.txt and rules.txt alone. */
inline int WorldPlayedFile(const std::string& name)
{
    const std::string l = worldkeep::Lower(name);
    return (l == "slots.txt" || l == "profiles.txt" || worldkeep::EndsWith(l, ".meta") || worldkeep::EndsWith(l, ".platoon")) ? 1 : 0;
}
/* The game raises format.txt itself only from kFormatBefore: that step is the number alone. A world with an older number keeps it, so the
   world server runs every conversion step; the world server then makes its own copy too. */
inline bool HostRaises(unsigned int found) { return found == kFormatBefore; }
/* Joiner: at least one records store of that world is on this computer and holds no mark. */
inline bool JoinerDue(int storesThere, int storesMarked) { return storesThere > 0 && storesMarked < storesThere; }

/* ---- outcome ---- */
/* kNotNowLock / kNotNowReset: HOST pressed while a world server holds the world's lock or a reset runs - no attempt is made (a plain
   log line, no line on screen, no mark): the world keeps its number and backs up at the next HOST (not a retry). */
enum Outcome { kMade = 0, kSkippedSpace = 1, kFailed = 2, kNotNowLock = 3, kNotNowReset = 4 };
inline const char* OutcomeName(int o) { return o == kMade ? "made" : o == kSkippedSpace ? "skippedSpace" : o == kFailed ? "failed" : o == kNotNowLock ? "notNowLock" : o == kNotNowReset ? "notNowReset" : "?"; }
/* One attempt (owner ruling 2026-12-09): an attempt made - made, skipped for space or failed - marks the world (host) or the records
   stores (joiner) done; no attempt (lock held, reset running, anything else) marks nothing. */
inline bool MarkAfter(int outcome) { return outcome == kMade || outcome == kSkippedSpace || outcome == kFailed; }
/* HOST on a world that is due: -1 = the attempt starts now, else the reason none is made now. */
inline int HostNotNow(bool resetRunning, bool lockHeld) { return resetRunning ? kNotNowReset : lockHeld ? kNotNowLock : -1; }

/* ---- the copy's check: CRC-32 (IEEE, reflected 0xEDB88320) kept running over fixed-size chunks ---- */
const unsigned int kChunk = 1024u * 1024u;   /* bytes read and written at a time - a file is never held whole */
inline unsigned int CrcBegin() { return 0xFFFFFFFFu; }
inline unsigned int CrcStep(unsigned int c, const char* p, size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        c ^= (unsigned char)p[i];
        for (int k = 0; k < 8; ++k) c = (c & 1u) ? (c >> 1) ^ 0xEDB88320u : (c >> 1);
    }
    return c;
}
inline unsigned int CrcEnd(unsigned int c) { return c ^ 0xFFFFFFFFu; }
/* The copy is good only when the source as copied, the copy read back and the source read again agree on size and CRC. */
inline bool CopyChecks(unsigned long long srcSize, unsigned int srcCrc, unsigned long long copySize, unsigned int copyCrc, unsigned long long againSize, unsigned int againCrc)
{
    return copySize == srcSize && copyCrc == srcCrc && againSize == srcSize && againCrc == srcCrc;
}

/* ---- the waits (the title panel and the profile lobby) ---- */
/* HOST goes on the moment the backup ends - nothing waits for the end line (owner 2075: no hold); the end line is a log line too. */
const unsigned int kHeldPickMaxMs = 10000u;   /* a pick held through a backup is sent at most this long after the backup ended */
const unsigned int kStallMs       = 120000u;  /* a worker with no progress (no chunk, no file) this long is abandoned: a failed attempt */
inline bool CopyStalled(unsigned int msSinceProgress) { return msSinceProgress >= kStallMs; }
/* The title panel while a backup runs: leaving the panel goes (a waiting HOST is dropped); CANCEL abandons the copy (a failed
   attempt, marked) and then does what it does; PROFILES' own actions go (they ask the world server, never touch the files copied) but
   a profile's DELETE, which deletes its records store and save here, waits; everything else (JOIN, DELETE WORLD, RESET...) waits. */
enum PanelActStep { kActGoes = 0, kActWaits = 1, kActAbandons = 2 };
inline int PanelActWhileBackup(bool isCancel, bool isLeave, bool onProfiles, bool isProfDelete)
{
    if (isLeave) return kActGoes;
    if (isCancel) return kActAbandons;
    if (onProfiles && !isProfDelete) return kActGoes;
    return kActWaits;
}
/* A held profile pick is sent only on the link it was made on, only while the poll still runs (soon after the backup ended), and
   never once the join failed or was cancelled (owed is then 0). */
inline bool HeldPickGoes(unsigned int owed, long heldGen, long nowGen, unsigned int msSinceEnd)
{
    return owed != 0u && heldGen == nowGen && msSinceEnd <= kHeldPickMaxMs;
}
/* The admit clock (the JOIN / HOST press's 60 s wait for the world's WELCOME) does not count while a backup runs or holds the pick. */
inline bool AdmitClockPaused(bool backupRunning, bool pickHeld) { return backupRunning || pickHeld; }

/* ---- the space check (before copying, against the summed size) ---- */
const unsigned long long kMb = 1024ULL * 1024ULL;
inline bool SpaceEnough(unsigned long long need, bool freeKnown, unsigned long long freeBytes)
{
    if (!freeKnown) return true;   /* an unreadable free space does not stop the attempt: a short disk then fails the copy */
    return freeBytes >= need + kMb;   /* + the notes file and folder entries */
}
inline unsigned long long NeedMb(unsigned long long need) { const unsigned long long m = (need + kMb - 1ULL) / kMb; return m == 0ULL ? 1ULL : m; }

/* ---- the folder ---- */
/* The backups folder of the world folder worldDir (a full path): "backups" beside the folder the world folder is in - for a world in
   <data folder>\\worlds that is <data folder>\\backups, the game's own. When that folder has nothing beside it (a drive's or a network
   share's top) "backups" is made in it, beside the world folder. Never inside the world folder. "" = worldDir is not a full path. */
inline std::string BackupsTopFor(const std::string& worldDir)
{
    std::string d(worldDir);
    for (size_t i = 0; i < d.size(); ++i) if (d[i] == '/') d[i] = '\\';
    while (!d.empty() && d[d.size() - 1] == '\\') d.erase(d.size() - 1);
    const size_t cut = d.find_last_of('\\');
    if (cut == std::string::npos || cut == 0) return std::string();
    const std::string parent = d.substr(0, cut);
    const size_t up = parent.find_last_of('\\');
    std::string base = up == std::string::npos ? parent : parent.substr(0, up);
    if (base.empty() || (base.compare(0, 2, "\\\\") == 0 && base.find('\\', 2) == std::string::npos) || base == "\\") base = parent;
    std::string top = base + "\\" + kBackupsSub;
    if (worldkeep::Lower(top) == worldkeep::Lower(d)) top = base + "\\world-" + kBackupsSub;   /* the world folder itself has that name */
    return top;
}
/* A world name as one folder-name part: no character Windows refuses in a name, no control byte, no trailing dot or space. */
inline std::string NamePart(const std::string& world)
{
    std::string o;
    for (size_t i = 0; i < world.size(); ++i)
    {
        const unsigned char c = (unsigned char)world[i];
        o += (c < 0x20 || c == 0x7F || c == '\\' || c == '/' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|') ? '_' : (char)c;
    }
    while (!o.empty() && (o[o.size() - 1] == '.' || o[o.size() - 1] == ' ')) o.erase(o.size() - 1);
    while (!o.empty() && o[0] == ' ') o.erase(0, 1);
    return o.empty() ? std::string("world") : o;
}
inline std::string DateText(int y, int m, int d) { char b[32]; std::sprintf(b, "%04d-%02d-%02d", y, m, d); return b; }
/* "<world> before update <date>" (host), "<world> your copy before update <date>" (joiner); n > 1 = " (n)" after it. */
inline std::string FolderName(const std::string& world, int side, const std::string& date, int n)
{
    std::string s = NamePart(world) + (side == kSideJoiner ? " your copy" : "") + " before update " + date;
    if (n > 1) { char b[16]; std::sprintf(b, " (%d)", n); s += b; }
    return s;
}
/* A backup folder's name read back (FolderName's shape): its side, date and number. 0 = not a backup folder's name. */
inline int FolderNameRead(const std::string& name, int* side, std::string* date, int* n)
{
    const std::string key = " before update ", mine = " your copy";
    const size_t at = name.rfind(key);
    if (at == std::string::npos || at == 0 || name.size() < at + key.size() + 10) return 0;
    const std::string d = name.substr(at + key.size(), 10);
    for (size_t i = 0; i < d.size(); ++i) if ((i == 4 || i == 7) ? d[i] != '-' : (d[i] < '0' || d[i] > '9')) return 0;
    const std::string rest = name.substr(at + key.size() + 10);
    int num = 1;
    if (!rest.empty())
    {
        if (rest.size() < 4 || rest.compare(0, 2, " (") != 0 || rest[rest.size() - 1] != ')') return 0;
        num = 0;
        for (size_t i = 2; i + 1 < rest.size(); ++i) { if (rest[i] < '0' || rest[i] > '9' || num > 9999) return 0; num = num * 10 + (rest[i] - '0'); }
        if (num < 2) return 0;
    }
    *side = at >= mine.size() && name.compare(at - mine.size(), mine.size(), mine) == 0 ? kSideJoiner : kSideHost;
    *date = d; *n = num;
    return 1;
}
/* A copy is made in a folder of its final name with this at the end, and gets its final name when it is whole: a name without it is never
   an unfinished copy. */
const char* const kPartExt = ".part";
/* true = name is exactly the unfinished folder's name an attempt for this world and side makes (any date, any number an attempt tries) */
const int kFolderTries = 99;
inline bool PartOf(const std::string& name, const std::string& world, int side)
{
    if (!worldkeep::EndsWith(name, kPartExt)) return false;
    const std::string b = name.substr(0, name.size() - std::string(kPartExt).size());
    int s = 0, n = 0; std::string d;
    return FolderNameRead(b, &s, &d, &n) != 0 && n <= kFolderTries && b == FolderName(world, side, d, n);
}
/* TEST-ONLY `updatebackup check last`: the folder this game made in this launch (a full path) when there is one, else the newest
   backup folder name of this game's side among names (latest date, then highest number, then the last name) - "" = none. */
inline std::string PickLast(const std::string& madeThisLaunch, const std::vector<std::string>& names, int side)
{
    if (!madeThisLaunch.empty()) return madeThisLaunch;
    std::string best, bestDate; int bestN = 0;
    for (size_t i = 0; i < names.size(); ++i)
    {
        int s = 0, n = 0; std::string d;
        if (FolderNameRead(names[i], &s, &d, &n) == 0 || s != side) continue;
        if (best.empty() || d > bestDate || (d == bestDate && (n > bestN || (n == bestN && names[i] > best)))) { best = names[i]; bestDate = d; bestN = n; }
    }
    return best;
}

/* ---- the lines the player sees (owner 2072; a joiner reads "your copy of this world" in place of "this world") ---- */
inline std::string Subject(int side, bool capital)
{
    if (side == kSideJoiner) return capital ? "Your copy of this world" : "your copy of this world";
    return capital ? "This world" : "this world";
}
inline std::string StartLine(int side) { return "Backing up " + Subject(side, false) + " before updating..."; }
inline std::string DoneLine(int side, const std::string& folder)
{
    return Subject(side, true) + " was backed up before updating: " + folder + ".";
}
inline std::string SpaceLine(int side, unsigned long long needBytes)
{
    char b[32]; std::sprintf(b, "%llu", NeedMb(needBytes));
    return "Not enough disk space to back up " + Subject(side, false) + " before updating (needs about " + b
           + " MB). The world was opened without a backup.";
}
inline std::string FailedLine(int side) { return "Backing up " + Subject(side, false) + " failed. The world was opened anyway."; }
inline std::string EndLine(int side, int outcome, const std::string& folder, unsigned long long needBytes)
{
    return outcome == kMade ? DoneLine(side, folder) : outcome == kSkippedSpace ? SpaceLine(side, needBytes) : FailedLine(side);
}

/* ---- how far the copy is, and the time left ----
   A copy's work is counted in units: a file's bytes, plus kFileUnits for each file (a small file costs its own opening and flush, not
   its bytes). Every byte passes three times - copied, the copy read back, the source read again - so workBytes counts to three times
   the files' size. */
const unsigned long long kFileUnits = 128ULL * 1024ULL;
inline unsigned long long UnitsOf(unsigned long long workBytes, unsigned long long files) { return workBytes / 3ULL + files * kFileUnits; }
/* 0-99 while the copy runs: 100 is never said before it has ended */
inline int PercentOf(unsigned long long done, unsigned long long total)
{
    if (total == 0ULL) return 0;
    if (done >= total) return 99;
    const int p = (int)((double)done * 100.0 / (double)total);
    return p > 99 ? 99 : p;
}
/* THE TIME LEFT, from the speed of the last kWindowMs. A sample each kSampleMs gives (work left) / (speed over the window); the kept
   number of seconds runs down with the clock and moves a tenth of the way to each new sample. Nothing is said for the first kFirstMs.
   The minutes said go down once the kept number has been lower for kDownMs without a break, and go up only when it has been two
   minutes or more above them for kUpMs without a break (the copy really became slower) - so the line never jumps up and down.
   Times are GetTickCount values (wrap-safe). */
struct Estimate
{
    enum { kRing = 21, kSampleMs = 500, kWindowMs = 10000, kFirstMs = 8000, kDownMs = 2000, kUpMs = 10000 };
    unsigned int atMs[kRing]; unsigned long long at[kRing];
    int n, head;             /* samples kept, and the newest one's place */
    unsigned int startMs, lowMs, highMs;
    bool low, high;
    double left;             /* seconds; below 0 = no speed measured yet */
    int shown;               /* minutes said; 0 = less than one; -1 = nothing said yet */
    Estimate() : n(0), head(0), startMs(0), lowMs(0), highMs(0), low(false), high(false), left(-1.0), shown(-1)
    { for (int i = 0; i < kRing; ++i) { atMs[i] = 0; at[i] = 0ULL; } }
    static int MinutesOf(double sec) { if (sec < 60.0) return 0; if (sec > 5999940.0) return 99999; return (int)(sec / 60.0 + 0.5); }
    void Step(unsigned long long done, unsigned long long total, unsigned int nowMs)
    {
        if (n == 0) { startMs = nowMs; atMs[0] = nowMs; at[0] = done; head = 0; n = 1; return; }
        const unsigned int gap = nowMs - atMs[head];
        if (gap < (unsigned int)kSampleMs) return;
        head = (head + 1) % kRing; atMs[head] = nowMs; at[head] = done;
        if (n < kRing) ++n;
        int k = 1;                /* the oldest sample inside the window, the one before the newest at least */
        while (k + 1 < n && nowMs - atMs[(head + kRing - (k + 1)) % kRing] <= (unsigned int)kWindowMs) ++k;
        const int old = (head + kRing - k) % kRing;
        const unsigned int span = nowMs - atMs[old];
        if (left >= 0.0) { left -= (double)gap / 1000.0; if (left < 0.0) left = 0.0; }
        if (span != 0u && done > at[old])
        {
            const double speed = (double)(done - at[old]) * 1000.0 / (double)span;
            const double now = done >= total ? 0.0 : (double)(total - done) / speed;
            left = left < 0.0 ? now : left + (now - left) * 0.1;
        }
        if (left < 0.0 || nowMs - startMs < (unsigned int)kFirstMs) return;
        const int m = MinutesOf(left);
        if (shown < 0) { shown = m; return; }
        if (m < shown) { if (!low) { low = true; lowMs = nowMs; } else if (nowMs - lowMs >= (unsigned int)kDownMs) { shown = m; low = false; } }
        else low = false;
        if (m >= shown + 2) { if (!high) { high = true; highMs = nowMs; } else if (nowMs - highMs >= (unsigned int)kUpMs) { shown = m; high = false; } }
        else high = false;
    }
};

/* ---- THE PROGRESS WORDS, all of them here: the game's progress panel, HOST GAME's line and the world server's window ---- */
const unsigned int kPanelAfterMs = 2000u;   /* a copy that ends sooner shows no panel */
inline std::string LeftLine(int minutes)
{
    if (minutes < 0) return std::string();
    if (minutes == 0) return "Less than a minute left";
    if (minutes == 1) return "About 1 minute left";
    char b[48]; std::sprintf(b, "About %d minutes left", minutes);
    return b;
}
inline std::string PercentLine(int side, int percent) { char b[16]; std::sprintf(b, " %d%%", percent); return StartLine(side) + b; }
/* the two on one line, in the world server's window (the panel has the time left on its own line below the bar) */
inline std::string WindowLine(int side, int percent, int minutes)
{
    const std::string left = LeftLine(minutes);
    return PercentLine(side, percent) + (left.empty() ? std::string() : " - " + left);
}

/* ---- the notes file (plain text; a later repair patch reads it) ----
   v1<TAB>shared-wastelands-update-backup
   v1<TAB>release<TAB><release>          v1<TAB>format<TAB><n>       v1<TAB>formatof<TAB><what n is of>
   v1<TAB>world<TAB><name>               v1<TAB>worldid<TAB><id or ->
   v1<TAB>side<TAB>host|joiner|server    v1<TAB>profile<TAB><id>     (one line per profile)
   v1<TAB>mod<TAB><name|version|crc>     (one line per active mod, load order)
   v1<TAB>from<TAB><top>\t<full path the files came from>   (one line per copied folder: world, records/<store>, saves/<folder>)
   v1<TAB>file<TAB><path><TAB><size><TAB><crc 8 hex>        (the export manifest's row)
   v1<TAB>end<TAB><file count>
   side server: the world folder alone - no profile line, no records/ and no saves/ rows, and the mod line says the world server
   does not know the game's mods. */
struct From { std::string top, path; };
/* formatOf: what the format number is of - "world folder" (host) or "records store (joiner: no world folder)" (a joiner has no world
   folder; format is then the format number its records stores read). The release that writes these raises modversion.h. */
struct Notes
{
    std::string release, world, worldId, formatOf; unsigned int format; int side;
    std::vector<std::string> profiles, mods;
    std::vector<From> from;
    std::vector<worldkeep::FileRow> rows;
    Notes() : format(0), side(kSideHost) {}
};
inline std::string Field(const std::string& s)
{
    std::string o(s);
    for (size_t i = 0; i < o.size(); ++i) if (o[i] == '\t' || o[i] == '\r' || o[i] == '\n') o[i] = ' ';
    return o;
}
inline std::string NotesFormat(const Notes& n)
{
    char f[16]; std::sprintf(f, "%u", n.format);
    std::string o = std::string("v1\t") + kNotesKind + "\n";
    o += "v1\trelease\t" + Field(n.release) + "\n";
    o += std::string("v1\tformat\t") + f + "\n";
    if (!n.formatOf.empty()) o += "v1\tformatof\t" + Field(n.formatOf) + "\n";
    o += "v1\tworld\t" + Field(n.world) + "\n";
    o += "v1\tworldid\t" + (n.worldId.empty() ? std::string("-") : Field(n.worldId)) + "\n";
    o += std::string("v1\tside\t") + SideName(n.side) + "\n";
    for (size_t i = 0; i < n.profiles.size(); ++i) o += "v1\tprofile\t" + Field(n.profiles[i]) + "\n";
    for (size_t i = 0; i < n.mods.size(); ++i) o += "v1\tmod\t" + Field(n.mods[i]) + "\n";
    for (size_t i = 0; i < n.from.size(); ++i) o += "v1\tfrom\t" + Field(n.from[i].top) + "\t" + Field(n.from[i].path) + "\n";
    for (size_t i = 0; i < n.rows.size(); ++i)
        o += "v1\tfile\t" + n.rows[i].path + "\t" + worldkeep::U64(n.rows[i].size) + "\t" + worldkeep::Hex8(n.rows[i].crc) + "\n";
    o += "v1\tend\t" + worldkeep::U64((unsigned long long)n.rows.size()) + "\n";
    return o;
}
/* 1 = a whole notes file (the kind line first, an end line whose count matches the file lines, nothing after it). */
inline int NotesParse(const std::string& text, Notes* n, std::string* why)
{
    *n = Notes();
    std::vector<std::string> lines;
    size_t at = 0;
    while (at < text.size())
    {
        size_t e = text.find('\n', at); if (e == std::string::npos) e = text.size();
        std::string l = text.substr(at, e - at);
        if (!l.empty() && l[l.size() - 1] == '\r') l.erase(l.size() - 1);
        lines.push_back(l); at = e + 1;
    }
    if (lines.empty() || lines[0] != std::string("v1\t") + kNotesKind) { *why = "the first line is not an update backup's"; return 0; }
    for (size_t i = 1; i < lines.size(); ++i)
    {
        std::vector<std::string> f; worldkeep::SplitTabs(lines[i], &f);
        if (f.size() < 3 || f[0] != "v1") { *why = "line " + worldkeep::U64((unsigned long long)i + 1ULL) + " is not a notes line"; return 0; }
        const std::string& k = f[1];
        if (k == "end")
        {
            unsigned long long c = 0;
            if (f.size() != 3 || !worldkeep::ParseU64(f[2], &c) || c != (unsigned long long)n->rows.size()) { *why = "the end line's count is not the number of file lines"; return 0; }
            for (size_t j = i + 1; j < lines.size(); ++j) if (!lines[j].empty()) { *why = "there are lines after the end line"; return 0; }
            return 1;
        }
        if (k == "file")
        {
            worldkeep::FileRow r;
            if (f.size() != 5 || !worldkeep::ExportPathOk(f[2]) || !worldkeep::ParseU64(f[3], &r.size) || !worldkeep::ParseHex8(f[4], &r.crc))
            { *why = "line " + worldkeep::U64((unsigned long long)i + 1ULL) + " is not a file line"; return 0; }
            r.path = f[2]; n->rows.push_back(r);
        }
        else if (k == "from" && f.size() == 4) { From x; x.top = f[2]; x.path = f[3]; n->from.push_back(x); }
        else if (f.size() != 3) { *why = "line " + worldkeep::U64((unsigned long long)i + 1ULL) + " has the wrong number of fields"; return 0; }
        else if (k == "release") n->release = f[2];
        else if (k == "format") { unsigned long long v = 0; if (!worldkeep::ParseU64(f[2], &v) || v > 999999999ULL) { *why = "the format line is not a number"; return 0; } n->format = (unsigned int)v; }
        else if (k == "formatof") n->formatOf = f[2];
        else if (k == "world") n->world = f[2];
        else if (k == "worldid") n->worldId = f[2] == "-" ? std::string() : f[2];
        else if (k == "side") { if (f[2] != "host" && f[2] != "joiner" && f[2] != "server") { *why = "the side is neither host, joiner nor server"; return 0; } n->side = f[2] == "joiner" ? kSideJoiner : f[2] == "server" ? kSideServer : kSideHost; }
        else if (k == "profile") n->profiles.push_back(f[2]);
        else if (k == "mod") n->mods.push_back(f[2]);
        /* any other key: a later release's line - read past */
    }
    *why = "there is no end line (the notes file is cut short)";
    return 0;
}
/* Every row of the notes against the files found in the backup folder (the notes file itself left out): worldkeep::ManifestVerify -
   kManOk, or the first mismatch and its path in *which. */
inline int NotesCheck(const Notes& n, const std::vector<worldkeep::FileRow>& there, std::string* which)
{
    return worldkeep::ManifestVerify(n.rows, there, which);
}

}   /* namespace upbackup */
