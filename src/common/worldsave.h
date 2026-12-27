#pragma once
/* A WORLD'S SAVES - the pure rules: names, the notes file, which saves a world lists, which autosaves go, and for every file name a world
   folder can hold what a save takes of it and where a loaded world's copy comes from. No files touched (worldsavefs.h does the file work).
   Compiled into the world server, the game and the offline suite. C++03 (VS2010).

   ON DISK: <folder above the worlds>\saves\<world folder name>\<yyyymmdd-hhmmss>-auto|manual\ (SavesTopFor; the time is UTC, so names
   sort by time). It holds the world's files and the notes file save.txt (Notes), which is written last inside "<name>.part"; then the
   folder gets its name. A folder without a whole notes file is not a save. A ".part" folder is a save not finished or one being
   deleted: the world server's next start removes it.
   LISTED: a save belongs to a world when its ids and the world's share one (SharesId), so a new world under an old name never shows
   another world's saves, and a world still lists its saves after it was loaded or reset.
   AN AUTOSAVE is made when the world is hosted and somebody was in it since its newest save. "Somebody was in it" is a number in
   the world's played.txt, raised at every arrival; every save's notes hold the number at that moment (AutosaveDue).
   LOADING puts a COPY of the save in the world's place under a new id. The world as it was is kept as "<name> - before loading <n>".
   Its files come from three places (LoadOf): the save (the world's state), the world as it was (who may enter, the passwords and the
   host's settings), or both (numbers that may never go back). */
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
#include "moneywire.h"
#include "tradewire.h"
#include "worldreset.h"   /* worldreset::ResetClassify and its name rules; worldkeep, coopworld, coopcfg through it */

namespace worldsave {

const char* const kSavesSub    = "saves";        /* beside worlds\ in the data folder */
const char* const kNotesFile   = "save.txt";
const char* const kPartSuffix  = ".part";
const char* const kPlayedFile  = "played.txt";   /* <world folder>\played.txt: how many arrivals this world has seen (PlayedFormat) */
const char* const kLoadingSuffix = ".loading";   /* <world folder>.loading\: the loaded world while it is made */
const char* const kStageMark = "loading.txt";    /* in that folder, written first (StageMarkText): a world can have such a name too, and is never taken for it */
const unsigned int kStageTries = 9;              /* <world folder>.loading, .loading-2 .. .loading-9: the first that nothing else has */
const char* const kOldWorldMid = " - before loading ";
const size_t kKeepAutos = 3;                     /* the newest autosaves kept; a manual save is never removed by itself */
const unsigned int kOldWorldNameTries = 1000;

/* ---- the world server's command line and its exit codes ----
   --load-save <save folder name>    --delete-save <save folder name>    (each alone, with --root and --world as --rename-world)
   0 done; 1 failed, the world is as it was; 2 no such world or save, or a wrong name; 4 (swformat::kServerExitWorldLocked) a world
   server runs this world, or a program holds a file in its folder; 6 a file this build cannot read, or a save of a newer build; 7 no
   free name for the world as it was; kExitDiskFull the disk is full, the world is as it was; kExitLoadHalfway the load stopped between
   its two renames and could not be finished or undone: the next start of the world server, or the same command again, finishes it. */
const char* const kArgLoad   = "--load-save";
const char* const kArgDelete = "--delete-save";
const int kExitDiskFull    = 39;
const int kExitLoadHalfway = 40;

/* ---- the save asked for while the world runs: message 118, both ways ----
   up (the owner's game): {u32 ask}, ask any number but 0. down (to that game alone): {u32 ask, u32 code, str16 folder}, once, when the
   save is finished or refused; folder is the save's name when code is kSaveDone. */
const unsigned int kMsgWorldSave = 118;
enum SaveCode { kSaveDone = 0,
                kSaveNotOwner = 1,    /* only the world's owner may ask */
                kSaveRunning  = 2,    /* another save is being made */
                kSaveDiskFull = 3,
                kSaveFailed   = 4,    /* a file could not be taken; the server's log says which */
                kSaveStopping = 5,    /* the world is stopping */
                kSaveCodeCount = 6 };
inline const char* SaveCodeName(int c)
{
    return c == kSaveDone ? "done" : c == kSaveNotOwner ? "refused: not the world's owner" : c == kSaveRunning ? "refused: another save is being made"
         : c == kSaveDiskFull ? "failed: the disk is full" : c == kSaveFailed ? "failed" : c == kSaveStopping ? "refused: the world is stopping" : "?";
}
inline void PutU32(std::vector<char>* b, unsigned int v) { for (int i = 0; i < 4; ++i) b->push_back((char)((v >> (8 * i)) & 0xFF)); }
inline unsigned int GetU32(const char* p) { unsigned int v = 0; for (int i = 0; i < 4; ++i) v |= (unsigned int)(unsigned char)p[i] << (8 * i); return v; }
inline std::vector<char> EncodeAsk(unsigned int ask) { std::vector<char> b; PutU32(&b, ask); return b; }
inline bool DecodeAsk(const char* p, size_t n, unsigned int* ask)
{
    if (n != 4) return false;
    *ask = GetU32(p);
    return *ask != 0;
}
struct Answer { unsigned int ask, code; std::string folder; Answer() : ask(0), code(kSaveFailed) {} };
inline std::vector<char> EncodeAnswer(const Answer& a)
{
    std::vector<char> b;
    PutU32(&b, a.ask); PutU32(&b, a.code);
    const size_t n = a.folder.size() > 64 ? 64 : a.folder.size();
    b.push_back((char)n); b.push_back(0);
    b.insert(b.end(), a.folder.begin(), a.folder.begin() + n);
    return b;
}
inline bool DecodeAnswer(const char* p, size_t n, Answer* out)
{
    if (n < 10) return false;
    Answer a; a.ask = GetU32(p); a.code = GetU32(p + 4);
    const size_t len = (size_t)(unsigned char)p[8] | ((size_t)(unsigned char)p[9] << 8);
    if (a.ask == 0 || a.code >= (unsigned int)kSaveCodeCount || len > 64 || n != 10 + len) return false;
    a.folder.assign(p + 10, p + 10 + len);
    *out = a;
    return true;
}

/* ---- a save's folder name ---- */
enum Kind { kAuto = 0, kManual = 1 };
inline const char* KindName(int k) { return k == kManual ? "manual" : "auto"; }
inline std::string FolderName(int y, int mo, int d, int h, int mi, int s, int kind)
{
    char b[48]; std::sprintf(b, "%04d%02d%02d-%02d%02d%02d-%s", y, mo, d, h, mi, s, KindName(kind));
    return b;
}
/* true = name is exactly a save's folder name (any case) */
inline bool FolderNameParse(const std::string& name, int* kind)
{
    const std::string l = worldkeep::Lower(name);
    if (l.size() < 20 || l[8] != '-' || l[15] != '-') return false;
    for (size_t i = 0; i < 15; ++i) if (i != 8 && (l[i] < '0' || l[i] > '9')) return false;
    const std::string how = l.substr(16);
    if (how != "auto" && how != "manual") return false;
    if (kind != 0) *kind = how == "manual" ? kManual : kAuto;
    return true;
}
inline bool PartNameIs(const std::string& name)
{
    const std::string l = worldkeep::Lower(name), p(kPartSuffix);
    return l.size() > p.size() && worldkeep::EndsWith(l, kPartSuffix) && FolderNameParse(l.substr(0, l.size() - p.size()), 0);
}
/* The saves folder that holds every world's saves: "saves" beside the folder the world folder is in - for a world in <data folder>\worlds
   that is <data folder>\saves. When that folder has nothing beside it (a drive's or a network share's top) "saves" is made in it, beside
   the world folder, named "~saves": no world can have a name with '~'. "" = worldDir is not a full path. */
inline std::string SavesTopFor(const std::string& worldDir)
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
    if (base == parent) return base + "\\~" + kSavesSub;
    std::string top = base + "\\" + kSavesSub;
    if (worldkeep::Lower(top) == worldkeep::Lower(d) || worldkeep::Lower(top) == worldkeep::Lower(parent)) top = base + "\\world-" + kSavesSub;   /* the world folder, or the folder of the worlds, has that name itself */
    return top;
}
/* This world's saves: SavesTopFor + the world folder's own name. */
inline std::string SavesDirFor(const std::string& worldDir)
{
    std::string d(worldDir);
    while (!d.empty() && (d[d.size() - 1] == '\\' || d[d.size() - 1] == '/')) d.erase(d.size() - 1);
    const std::string top = SavesTopFor(d);
    const size_t cut = d.find_last_of("\\/");
    return (top.empty() || cut == std::string::npos) ? std::string() : top + "\\" + d.substr(cut + 1);
}

/* ---- the notes file (save.txt) ---- */
struct Notes
{
    long long atUnix; std::string utcText, localText; int kind;
    std::string world;                /* its name when it was saved */
    std::vector<std::string> ids;     /* the world's ids then, oldest first; the last is the one it had */
    std::string mod; unsigned int protocol, format;   /* format: the world folder's (format.txt), 0 = none */
    unsigned long long played;        /* the world's number of arrivals (played.txt) */
    unsigned long long files, bytes;  /* the notes file not counted */
    Notes() : atUnix(0), kind(kAuto), protocol(0), format(0), played(0ULL), files(0ULL), bytes(0ULL) {}
};
inline std::string Num(unsigned long long v) { return worldkeep::U64(v); }
inline bool NumParse(const std::string& s, unsigned long long* v)
{
    if (s.empty() || s.size() > 18 || s.find_first_not_of("0123456789") != std::string::npos) return false;
    unsigned long long r = 0ULL;
    for (size_t i = 0; i < s.size(); ++i) r = r * 10ULL + (unsigned long long)(s[i] - '0');
    *v = r;
    return true;
}
inline std::string NotesFormat(const Notes& n)
{
    std::string ids;
    for (size_t i = 0; i < n.ids.size(); ++i) ids += (i == 0 ? "" : ",") + n.ids[i];
    return "swsave\t1\nwhen\t" + Num((unsigned long long)(n.atUnix < 0 ? 0 : n.atUnix)) + "\t" + n.utcText + "\t" + n.localText + "\nhow\t" + KindName(n.kind)
         + "\nworld\t" + n.world + "\nids\t" + ids + "\nmod\t" + n.mod + "\nprotocol\t" + Num(n.protocol) + "\nformat\t" + Num(n.format) + "\nplayed\t" + Num(n.played)
         + "\nfiles\t" + Num(n.files) + "\nbytes\t" + Num(n.bytes) + "\nend\n";
}
/* false = not a whole notes file this build reads (the end line is missing, a line is missing, or the version is another) */
inline bool NotesParse(const std::string& text, Notes* out)
{
    if (text.size() < 5 || text.compare(text.size() - 4, 4, "end\n") != 0) return false;
    Notes n; unsigned have = 0; std::string::size_type at = 0;
    bool first = true;
    while (at < text.size())
    {
        const std::string::size_type nl = text.find('\n', at);
        if (nl == std::string::npos) return false;
        const std::string line = text.substr(at, nl - at);
        at = nl + 1;
        if (first) { if (line != "swsave\t1") return false; first = false; continue; }
        if (line == "end") { if (at != text.size()) return false; break; }
        const std::string::size_type tab = line.find('\t');
        if (tab == std::string::npos) return false;
        const std::string k = line.substr(0, tab), v = line.substr(tab + 1);
        unsigned long long u = 0ULL;
        if (k == "when")
        {
            const std::string::size_type t1 = v.find('\t'), t2 = t1 == std::string::npos ? t1 : v.find('\t', t1 + 1);
            if (t2 == std::string::npos || !NumParse(v.substr(0, t1), &u)) return false;
            n.atUnix = (long long)u; n.utcText = v.substr(t1 + 1, t2 - t1 - 1); n.localText = v.substr(t2 + 1); have |= 1u;
        }
        else if (k == "how") { if (v != "auto" && v != "manual") return false; n.kind = v == "manual" ? kManual : kAuto; have |= 2u; }
        else if (k == "world") { if (!coopworld::WorldNameOk(v, 0)) return false; n.world = v; have |= 4u; }
        else if (k == "ids")
        {
            std::string::size_type from = 0;
            for (;;)
            {
                const std::string::size_type c = v.find(',', from);
                const std::string one = v.substr(from, c == std::string::npos ? std::string::npos : c - from);
                if (!coopworld::WorldIdOk(one)) return false;
                n.ids.push_back(one);
                if (c == std::string::npos) break;
                from = c + 1;
            }
            have |= 8u;
        }
        else if (k == "mod") { n.mod = v; have |= 16u; }
        else if (k == "protocol") { if (!NumParse(v, &u)) return false; n.protocol = (unsigned int)u; have |= 32u; }
        else if (k == "format") { if (!NumParse(v, &u)) return false; n.format = (unsigned int)u; have |= 64u; }
        else if (k == "played") { if (!NumParse(v, &n.played)) return false; have |= 128u; }
        else if (k == "files") { if (!NumParse(v, &n.files)) return false; have |= 256u; }
        else if (k == "bytes") { if (!NumParse(v, &n.bytes)) return false; have |= 512u; }
        /* a line of another name is from a later build: passed over */
    }
    if (have != 1023u) return false;
    if (out != 0) *out = n;
    return true;
}

/* ---- the list ---- */
struct SaveRow { std::string folder; Notes notes; };
/* The ids of the world whose world.txt is worldTxt: the earlier ones, oldest first, then its own. Empty = it has none. */
inline std::vector<std::string> WorldIdsOf(const std::string& worldTxt)
{
    std::vector<std::string> ids; std::string id;
    if (!coopworld::WorldTxtParseEarlier(worldTxt, &ids, 0, 0)) ids.clear();
    if (coopworld::WorldTxtParseId(worldTxt, &id, 0) && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
    return ids;
}
inline bool SharesId(const std::vector<std::string>& a, const std::vector<std::string>& b)
{
    for (size_t i = 0; i < a.size(); ++i) if (std::find(b.begin(), b.end(), a[i]) != b.end()) return true;
    return false;
}
inline bool RowNewer(const SaveRow& a, const SaveRow& b)
{
    if (a.notes.atUnix != b.notes.atUnix) return a.notes.atUnix > b.notes.atUnix;
    return a.folder > b.folder;
}
/* The saves of the world with worldIds among found, newest first. */
inline std::vector<SaveRow> ListOf(const std::vector<SaveRow>& found, const std::vector<std::string>& worldIds)
{
    std::vector<SaveRow> out;
    for (size_t i = 0; i < found.size(); ++i) if (SharesId(found[i].notes.ids, worldIds)) out.push_back(found[i]);
    std::sort(out.begin(), out.end(), RowNewer);
    return out;
}
/* The autosaves to remove from a world's own list (ListOf): all but the newest keep, never justMade. Manual saves are never among them. */
inline std::vector<std::string> PruneAutos(const std::vector<SaveRow>& own, size_t keep, const std::string& justMade)
{
    std::vector<std::string> out;
    size_t kept = justMade.empty() ? 0 : 1;
    for (size_t i = 0; i < own.size(); ++i)
    {
        if (own[i].notes.kind != kAuto || own[i].folder == justMade) continue;
        if (kept < keep) ++kept; else out.push_back(own[i].folder);
    }
    return out;
}

/* ---- "somebody was in the world since the newest save" ---- */
inline std::string PlayedFormat(unsigned long long n) { return "v1\t" + Num(n) + "\n"; }
inline bool PlayedParse(const std::string& text, unsigned long long* n)
{
    if (text.compare(0, 3, "v1\t") != 0) return false;
    std::string v = text.substr(3);
    v = v.substr(0, v.find_first_of("\r\n"));
    return NumParse(v, n);
}
inline unsigned long long PlayedHigh(const std::vector<SaveRow>& own)
{
    unsigned long long h = 0ULL;
    for (size_t i = 0; i < own.size(); ++i) if (own[i].notes.played > h) h = own[i].notes.played;
    return h;
}
enum AutoWhy { kAutoDue = 0, kAutoNothing = 1 /* the folder holds no world yet */, kAutoNoId = 2 /* the world has no id a save could be told by */,
               kAutoNobody = 3 /* nobody was in it since the newest save */ };
/* marked: played.txt could be read (mark = its number). A world with records and no number yet was played by a build that wrote none. */
inline int AutosaveDue(bool holdsWorld, bool hasId, bool marked, unsigned long long mark, const std::vector<SaveRow>& own)
{
    if (!holdsWorld) return kAutoNothing;
    if (!hasId) return kAutoNoId;
    if (own.empty() || !marked) return kAutoDue;
    return mark > PlayedHigh(own) ? kAutoDue : kAutoNobody;
}
inline const char* AutoWhyText(int w)
{
    return w == kAutoDue ? "due" : w == kAutoNothing ? "the folder holds no world yet" : w == kAutoNoId ? "this world has no id yet" : "nobody was in the world since its newest save";
}

/* ---- EVERY FILE NAME OF A WORLD FOLDER: what a save takes, and where a loaded world's copy comes from ----
   worldreset::ResetClassify knows every name; the suite fails on a name it knows and this table does not decide.
   A HARD LINK is one file under two names, so only a file that is never written in place may be linked: every writer of it makes a new
   file beside it and renames that over it (the world server's WorldMove). A file written in place or appended to is kTakeCopy.
   SaveOf  kTakeCopy  copied, by the thread that writes it (files written in place, appended to, or written by the hosting game too)
           kTakeLink  a record's files, each with the version before it, and the players' own records, replaced by the writer thread: a
                      hard link. A write that stopped before its index line is put right from the version before it, in a loaded save as
                      in the world itself
           kTakeSide  a box record's .gens and .stale, replaced by the main thread once the record is stored: a hard link; which of them
                      are taken is settled just before the records, so none is newer than its record
           kTakeNot   not the world's state: the lock, logs, passwords, requests, temp files, backups, a host game's copies
           kTakeUnknown  a name this build does not know: not taken, named in the log
   LoadOf  kFromSave  the world's state, as it was saved
           kFromWorld the host's choices and the passwords: as they are now (a file that is not there now is not there after)
           kFromBoth  made new from both: world.txt, players, slots and the numbers that may never go back
           kFromNone  the loaded world starts without it */
enum Take { kTakeUnknown = 0, kTakeNot = 1, kTakeCopy = 2, kTakeLink = 3, kTakeSide = 4 };
inline bool TakeLinks(int take) { return take == kTakeLink || take == kTakeSide; }
enum LoadFrom { kFromNone = 0, kFromSave = 1, kFromWorld = 2, kFromBoth = 3 };
struct FileRule { const char* name; int take; int from; };
inline const FileRule* FileRules(size_t* n)
{
    static const FileRule r[] = {
        { "world.txt", kTakeCopy, kFromBoth }, { "profiles.txt", kTakeCopy, kFromBoth }, { "slots.txt", kTakeCopy, kFromBoth },
        { "uid_seats.txt", kTakeCopy, kFromBoth }, { "ground_seats.txt", kTakeCopy, kFromBoth }, { "world.gen", kTakeCopy, kFromBoth },
        { "own_high.txt", kTakeCopy, kFromBoth }, { "played.txt", kTakeCopy, kFromBoth },
        /* the host's choices */
        { "aliases.txt", kTakeCopy, kFromWorld }, { "owner.txt", kTakeCopy, kFromWorld }, { "options.txt", kTakeCopy, kFromWorld }, { "mods.txt", kTakeCopy, kFromWorld },
        { "rules.made", kTakeCopy, kFromWorld }, { "access.txt", kTakeCopy, kFromWorld }, { "bans.txt", kTakeCopy, kFromWorld }, { "admins.txt", kTakeCopy, kFromWorld },
        { "lookalike_list.txt", kTakeCopy, kFromWorld }, { "kenshi_api.cfg", kTakeCopy, kFromWorld },
        { "rules.txt", kTakeNot, kFromWorld },        /* the world, admin and owner passwords are lines of it */
        { "auth.txt", kTakeNot, kFromWorld }, { "admin-auth.txt", kTakeNot, kFromWorld }, { "owner-proven.txt", kTakeNot, kFromWorld },
        /* the world's state */
        { "format.txt", kTakeCopy, kFromSave }, { "fallen.txt", kTakeCopy, kFromSave }, { "teams.txt", kTakeCopy, kFromSave }, { "money.txt", kTakeCopy, kFromSave },
        { "trade.txt", kTakeCopy, kFromSave }, { "person_holders.txt", kTakeCopy, kFromSave }, { "uniques.txt", kTakeCopy, kFromSave },
        { "world_relations.txt", kTakeCopy, kFromSave }, { "town_losses.txt", kTakeCopy, kFromSave }, { "town_bars.txt", kTakeCopy, kFromSave },
        { "owed_people.txt", kTakeCopy, kFromSave }, { "owed_done.txt", kTakeCopy, kFromSave }, { "owed_meta.txt", kTakeCopy, kFromSave }, { "owed_lived.txt", kTakeCopy, kFromSave },
        { "research_boxes.txt", kTakeCopy, kFromSave }, { "research_takes.txt", kTakeCopy, kFromSave }, { "clock.txt", kTakeCopy, kFromSave }, { "areas.txt", kTakeCopy, kFromSave },
        { "pendingpos.txt", kTakeCopy, kFromSave }, { "queue.txt", kTakeCopy, kFromSave }, { "kept-pieces.txt", kTakeCopy, kFromSave }, { "kept-state.txt", kTakeCopy, kFromSave },
        { "player-towns.txt", kTakeCopy, kFromSave }, { "kept-towns.txt", kTakeCopy, kFromSave }, { "weather.txt", kTakeCopy, kFromSave }, { "homes.txt", kTakeCopy, kFromSave },
        { "dlgsaid.txt", kTakeCopy, kFromSave }, { "dlglocks.txt", kTakeCopy, kFromSave }, { "gone_notes.txt", kTakeCopy, kFromSave }, { "ground_gone_wait.txt", kTakeCopy, kFromSave },
        { "wholeaway.txt", kTakeCopy, kFromSave }, { "orphans.txt", kTakeCopy, kFromSave }, { "cagemark.txt", kTakeCopy, kFromSave }, { "placed-held.txt", kTakeCopy, kFromSave },
        { "recorded_areas.txt", kTakeCopy, kFromSave }, { "area_holders.txt", kTakeCopy, kFromSave }, { "town_versions.txt", kTakeCopy, kFromSave }, { "camps.txt", kTakeCopy, kFromSave },
        { "world_creator.txt", kTakeCopy, kFromSave }, { "shop-owed.txt", kTakeCopy, kFromSave }, { "holder_deletes.txt", kTakeCopy, kFromSave },
        /* one run of the world server, or a request to it */
        { "server.lock", kTakeNot, kFromNone }, { "server-refused.txt", kTakeNot, kFromNone }, { "startup.progress", kTakeNot, kFromNone }, { "host.key", kTakeNot, kFromNone },
        { "repair.txt", kTakeNot, kFromNone }, { kStageMark, kTakeNot, kFromNone },
        { "stop.request", kTakeNot, kFromNone }, { "stop.request.taken", kTakeNot, kFromNone }, { "netthrottle.request", kTakeNot, kFromNone },
        { "netthrottle.request.taken", kTakeNot, kFromNone }, { "loopstall.request", kTakeNot, kFromNone }, { "loopstall.request.taken", kTakeNot, kFromNone } };
    *n = sizeof(r) / sizeof(r[0]);
    return r;
}
inline bool PidTempIs(const std::string& lowerName) { std::string of; return worldreset::ResetPidTemp(lowerName, &of); }
/* The rule of one entry at the top of a world folder. */
inline FileRule RuleOf(const std::string& name, int isDir)
{
    FileRule u = { "", kTakeUnknown, kFromNone }, no = { "", kTakeNot, kFromNone };
    const int k = worldreset::ResetClassify(name, isDir);
    const std::string l = worldkeep::Lower(name);
    if (k == worldreset::kResetUnknown) return u;
    if (isDir)
    {
        if (l == "own") { FileRule o = { "own", kTakeLink, kFromSave }; return o; }   /* the players' own records, every file below it but temp files */
        return no;   /* repair, recycle, recover, a host game's mirrors, what an earlier build's reset set aside */
    }
    size_t n = 0; const FileRule* const r = FileRules(&n);
    for (size_t i = 0; i < n; ++i) if (l == r[i].name) return r[i];
    if (worldkeep::EndsWith(l, ".tmp") || worldkeep::EndsWith(l, ".1") || worldkeep::EndsWith(l, ".log") || PidTempIs(l)) return no;
    FileRule s = { "", kTakeCopy, kFromSave };
    if (coopqueue::QueueOwedNumberOf(l) != 0 || worldreset::ResetIsPlayerNote(l)) return s;
    if (l.size() > 13 && l.compare(0, 8, "deleted.") == 0 && worldkeep::EndsWith(l, ".bits")) return s;
    if (worldreset::ResetRecordFile(l, 0) != 0)
    {
        if (worldkeep::EndsWith(l, ".refused")) return no;
        s.take = kTakeLink;
        return s;
    }
    if (worldreset::ResetRecordSideFile(l))
    {
        if (worldkeep::EndsWith(l, ".gens") || worldkeep::EndsWith(l, ".stale")) { s.take = kTakeSide; return s; }
        return no;   /* a payload set aside */
    }
    return u;
}
/* A file somewhere below own\: every file is taken but a writer's temp file. Its .prev files are taken too: an index line can name one. */
inline bool OwnFileTaken(const std::string& name)
{
    const std::string l = worldkeep::Lower(name);
    return !worldkeep::EndsWith(l, ".tmp") && !PidTempIs(l);
}

/* ---- money and trades while a save waits for its moment ----
   A payment and a trade are written half by the games (the players' own records) and half by the world server (money.txt, trade.txt). A
   game writes its half first, and sends its message again until it is answered: a save that holds a game's half without the server's is
   put right by that game's next link, one that holds the server's half alone doubles or loses what was given. So from the moment the
   games are told to write what they hold back until the records are listed, those messages wait here, in the order they came. One whose
   sender has left by then is dropped: that game sends it again. */
struct HeldMsg { void* from; unsigned int connect; unsigned char type; std::vector<char> payload; HeldMsg() : from(0), connect(0), type(0) {} };
struct MoneyHold
{
    std::vector<HeldMsg> held;
    MoneyHold() {}
    static bool Is(int type) { return type == (int)moneyw::kMsgSend || type == (int)moneyw::kMsgApplied || type == (int)tradew::kMsgTrade; }
    /* true = kept back */
    bool Take(bool waits, void* from, unsigned int connect, int type, const std::vector<char>& payload)
    {
        if (!waits || !Is(type)) return false;
        HeldMsg m; m.from = from; m.connect = connect; m.type = (unsigned char)type; m.payload = payload;
        held.push_back(m);
        return true;
    }
};

/* ---- loading: the name of the world as it was, and a load that stopped half-way ---- */
/* "<name> - before loading <n>", name cut short just enough for a world name's limit. "" = no such name. */
inline std::string OldWorldName(const std::string& name, unsigned int n)
{
    if (n == 0 || !coopworld::WorldNameOk(name, 0)) return std::string();
    char b[16]; std::sprintf(b, "%u", n);
    const std::string suffix = std::string(kOldWorldMid) + b;
    std::string base(name);
    if (base.size() + suffix.size() > coopcfg::kCfgWorldFieldMax) base.erase(coopcfg::kCfgWorldFieldMax - suffix.size());
    while (!base.empty() && base[base.size() - 1] == ' ') base.erase(base.size() - 1);
    if (base.empty()) return std::string();
    const std::string out = base + suffix;
    return coopworld::WorldNameOk(out, 0) ? out : std::string();
}
/* The first of those names from n = 1 whose folder is none of taken (the names beside the world folder, any case). "" = none. */
inline std::string OldWorldPick(const std::string& name, const std::vector<std::string>& taken)
{
    for (unsigned int k = 1; k <= kOldWorldNameTries; ++k)
    {
        const std::string c = OldWorldName(name, k);
        if (c.empty()) return std::string();
        const std::string f = coopworld::WorldFolderName(c);
        bool there = false;
        for (size_t i = 0; i < taken.size() && !there; ++i) there = coopcfg::CfgLower(taken[i]) == f;
        if (!there) return c;
    }
    return std::string();
}
/* The name of the world as it was whose folder is folder: OldWorldName(name, n) for the n folder ends in. "" = folder is not one. */
inline std::string OldWorldNameOfFolder(const std::string& folder, const std::string& name)
{
    const std::string lf = coopcfg::CfgLower(folder), mid = coopcfg::CfgLower(kOldWorldMid);
    const std::string::size_type at = lf.rfind(mid);
    if (at == std::string::npos) return std::string();
    const std::string d = lf.substr(at + mid.size());
    if (d.empty() || d.size() > 4 || d[0] == '0' || d.find_first_not_of("0123456789") != std::string::npos) return std::string();
    unsigned int n = 0;
    for (size_t i = 0; i < d.size(); ++i) n = n * 10u + (unsigned int)(d[i] - '0');
    const std::string c = OldWorldName(name, n);
    return (!c.empty() && coopworld::WorldFolderName(c) == lf) ? c : std::string();
}
/* The world in oldFolder (its world.txt oldTxt) is the one the loaded world (loadedTxt, in its stage or in its place) was made from: the
   folder has the name a load gives, and the loaded world lists that world's id last. */
inline bool OldWorldIs(const std::string& loadedTxt, const std::string& oldFolder, const std::string& oldTxt)
{
    std::string name, id; std::vector<std::string> ids;
    if (!coopworld::WorldTxtParse(loadedTxt, &name, 0) || OldWorldNameOfFolder(oldFolder, name).empty()) return false;
    if (!coopworld::WorldTxtParseEarlier(loadedTxt, &ids, 0, 0) || ids.empty() || !coopworld::WorldTxtParseId(oldTxt, &id, 0)) return false;
    return ids[ids.size() - 1] == id;
}

}   /* namespace worldsave */
