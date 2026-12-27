#pragma once
/* THE DOWNLOADED COPY OF A JOINED WORLD GOES AFTER 30 DAYS WITHOUT PLAYING IT - the pure half (store.cpp does the files, at the title
   screen, once per game start).
   A joining game keeps the world's records it downloaded in <joined top>\<world name>~<8 hex of the world id>\mirror-k<16 hex>. That
   subfolder is nearly all of the joined folder's size and the next join downloads it again. The files beside it stay: they are small,
   and some hold a player's only copy of something.
   THE PLAY MARK (last-played.txt, inside the copy) is the only sign the age is judged by. The game writes it while the world is
   joined: when the world's record index is read, when a save finishes, when the link to the world server goes down in the world, when
   the world is left and at quit. It names the world and the player, the time, whether the link was up, and each squad record of this
   game's own that the world server has not confirmed. Its time is inside the file and under a checksum, so a backup tool or a copy
   that changes file dates changes nothing. A copy with no readable mark is kept.
   THE FILE: "swplayed 1 <worldId> <idHash> <stamp> <state> <clock>", one "u <record key> <writtenAt>" per unconfirmed record, then
   "end <rows> <FNV-64 hex of every byte above this line>". Tabs between fields. stamp = 100 ns since 1601; clock = unix seconds.
   THE FIRST-SEEN MARK (first-seen.txt): a copy made by a build that wrote no play mark gets, at the title screen, the time it was first
   looked at, and its 30 days run from there. Another file and another first word than the play mark's: a join never takes it for one,
   and the first play mark written removes it. Where a play mark file is there, readable or not, it counts for nothing.
   THE HALF STATES (joinedcleanfiles.h). The copy is renamed to mirror_k<16 hex> first, then an empty kept record table is written under
   the old name with the old table's file time, and only then are the renamed folder's files deleted one by one, the marks last. A join
   opens no mirror_ folder, so from the rename on the world has no copy and everything is downloaded. The table names the world id: the
   join's folder search finds a world its host has renamed by that id alone (JoinedKeptTableId, which reads the renamed folder's table
   too, so the folder is found between the rename and the new table as well). A mirror_ folder found at a later start is finished.
   Pure: no files, no Windows calls. C++03. */
#include <string>
#include <vector>
#include <map>
#include <cstdio>
#include "mirrorkeep.h"
#include "queuejournal.h"   /* QueueOwedNumberOf: the own files of writes the journal file had no room for */

namespace joinedclean {

const char* const kMarkFile = "last-played.txt";
const char* const kMarkMagic = "swplayed";
const char* const kSeenFile = "first-seen.txt";
const char* const kSeenMagic = "swfirstseen";
const long long kEmptyTableMax = 200;   /* bytes: a kept table no longer than this holds no record */
const unsigned int kMarkVersion = 1u;
const int kCleanDays = 30;
const unsigned long long kDayTicks = 864000000000ULL;   /* one day in 100 ns */
const size_t kMarkMaxRows = 65536;

/* THE STATE a mark carries. play = in the world, the link up; down = in the world, the link down (what the game writes after this mark
   is not sent, and a crash would leave it unlisted); closed = the world was left or the game quit, and the list is complete */
enum { kMarkPlay = 1, kMarkDown = 2, kMarkClosed = 3 };
struct Mark
{
    std::string worldId, idHash;
    unsigned long long stamp;
    int state;
    long long clock;
    std::map<std::string, long long> unsent;   /* record key -> its writtenAt */
    Mark() : stamp(0ULL), state(kMarkPlay), clock(0) {}
};
/* false = not writable (a field with a tab or line break, too many rows): the caller then leaves no mark, and no mark = kept */
inline bool MarkFormat(const Mark& m, std::string* out)
{
    if (m.worldId.empty() || m.idHash.empty() || !mirrorkeep::FieldOk(m.worldId) || !mirrorkeep::FieldOk(m.idHash)) return false;
    if (m.stamp == 0ULL || m.state < kMarkPlay || m.state > kMarkClosed || m.clock < 0 || m.unsent.size() > kMarkMaxRows) return false;
    std::string t = std::string(kMarkMagic) + "\t" + mirrorkeep::U64Text(kMarkVersion) + "\t" + m.worldId + "\t" + m.idHash + "\t" + mirrorkeep::U64Text(m.stamp)
                  + "\t" + mirrorkeep::I64Text((long long)m.state) + "\t" + mirrorkeep::I64Text(m.clock) + "\n";
    for (std::map<std::string, long long>::const_iterator u = m.unsent.begin(); u != m.unsent.end(); ++u)
    {
        if (u->first.empty() || !mirrorkeep::FieldOk(u->first)) return false;
        t += "u\t" + u->first + "\t" + mirrorkeep::I64Text(u->second) + "\n";
    }
    t += "end\t" + mirrorkeep::U64Text((unsigned long long)m.unsent.size()) + "\t" + mirrorkeep::Hex16(mirrorkeep::Fnv64(t)) + "\n";
    *out = t;
    return true;
}
/* true = a whole mark of this world and player; anything else (another world's or player's, torn, changed) is no mark */
inline bool MarkParse(const std::string& text, const std::string& worldId, const std::string& idHash, Mark* out)
{
    const std::string::size_type endAt = text.rfind("\nend\t");
    if (endAt == std::string::npos || text[text.size() - 1] != '\n') return false;
    std::vector<std::string> e;
    mirrorkeep::SplitTabs(text.substr(endAt + 1, text.size() - endAt - 2), &e);
    unsigned long long count = 0, got = 0;
    if (e.size() != 3 || e[0] != "end" || !mirrorkeep::ParseU64(e[1], &count) || e[2] != mirrorkeep::Hex16(mirrorkeep::Fnv64(text.substr(0, endAt + 1)))) return false;
    const size_t nl = text.find('\n');
    std::vector<std::string> h;
    mirrorkeep::SplitTabs(text.substr(0, nl), &h);
    Mark m; long long st = 0;
    if (h.size() != 7 || h[0] != kMarkMagic || h[1] != mirrorkeep::U64Text(kMarkVersion)) return false;
    if (worldId.empty() || h[2] != worldId || idHash.empty() || h[3] != idHash) return false;
    if (!mirrorkeep::ParseU64(h[4], &m.stamp) || m.stamp == 0ULL || !mirrorkeep::ParseI64(h[5], &st) || st < kMarkPlay || st > kMarkClosed
        || !mirrorkeep::ParseI64(h[6], &m.clock) || m.clock < 0) return false;
    m.worldId = h[2]; m.idHash = h[3]; m.state = (int)st;
    for (size_t at = nl + 1; at < endAt + 1; )
    {
        const size_t lf = text.find('\n', at);
        std::vector<std::string> f; long long w = 0;
        mirrorkeep::SplitTabs(text.substr(at, lf - at), &f);
        at = lf + 1; ++got;
        if (f.size() != 3 || f[0] != "u" || f[1].empty() || !mirrorkeep::ParseI64(f[2], &w)) return false;
        m.unsent[f[1]] = w;
    }
    if (got != count || m.unsent.size() != (size_t)count) return false;
    *out = m;
    return true;
}
/* "swfirstseen 1 <worldId> <idHash> <stamp>" and the same end line */
inline bool SeenFormat(const std::string& worldId, const std::string& idHash, unsigned long long stamp, std::string* out)
{
    if (worldId.empty() || idHash.empty() || !mirrorkeep::FieldOk(worldId) || !mirrorkeep::FieldOk(idHash) || stamp == 0ULL) return false;
    const std::string t = std::string(kSeenMagic) + "\t1\t" + worldId + "\t" + idHash + "\t" + mirrorkeep::U64Text(stamp) + "\n";
    *out = t + "end\t0\t" + mirrorkeep::Hex16(mirrorkeep::Fnv64(t)) + "\n";
    return true;
}
inline bool SeenParse(const std::string& text, const std::string& worldId, const std::string& idHash, unsigned long long* stamp)
{
    const size_t nl = text.find('\n');
    std::vector<std::string> h; std::string whole; unsigned long long v = 0ULL;
    if (nl == std::string::npos) return false;
    mirrorkeep::SplitTabs(text.substr(0, nl), &h);
    if (h.size() != 5 || !mirrorkeep::ParseU64(h[4], &v) || !SeenFormat(worldId, idHash, v, &whole) || whole != text) return false;
    *stamp = v;
    return true;
}
/* THE SIGN a copy's age is judged by: its play mark; the first-seen mark only where no play mark file is there at all */
enum { kSignNone = 0, kSignPlay = 1, kSignSeen = 2 };
inline int SignOf(int markThere, int markOk, unsigned long long markStamp, int seenOk, unsigned long long seenStamp, unsigned long long* stamp)
{
    const int s = markThere != 0 ? (markOk != 0 ? (int)kSignPlay : (int)kSignNone) : seenOk != 0 ? (int)kSignSeen : (int)kSignNone;
    *stamp = s == kSignPlay ? markStamp : s == kSignSeen ? seenStamp : 0ULL;
    return s;
}
/* A record this game wrote in the last seconds was handed to the link and only its answer is still on the way: not counted as unsent.
   Only while the world server is still heard - the link reads up for half a minute after its computer is gone, and what was written
   in that time reached nobody. A live link is heard at least every half second (ENet's ping). */
const long long kOnTheWaySec = 10;
const unsigned int kHeardMs = 3000u;
inline int OnTheWay(int linkUp, unsigned int silentMs, long long writtenAt, long long now)
{
    return (linkUp != 0 && silentMs <= kHeardMs && writtenAt >= now - kOnTheWaySec && writtenAt <= now + kOnTheWaySec) ? 1 : 0;
}
/* AT THE NEXT JOIN: is the kept record `key` still one the last session left unsent? Its mark lists it at this very stamp, or the last
   mark was a link-down one and the record was written after it (with the link down no record arrives, so this game wrote it). An
   area's own save has its own state file and is not asked here. */
inline int CarriesUnsent(const Mark& last, const std::string& key, long long writtenAt)
{
    const std::map<std::string, long long>::const_iterator u = last.unsent.find(key);
    if (u != last.unsent.end() && u->second == writtenAt) return 1;
    return (last.state == kMarkDown && writtenAt >= last.clock) ? 1 : 0;
}

/* ---- the folder names ---- */
inline bool AllOf(const std::string& s, const char* set) { return !s.empty() && s.find_first_not_of(set) == std::string::npos; }
inline bool StartsWith(const std::string& s, const char* p) { const std::string q(p); return s.compare(0, q.size(), q) == 0; }
inline bool EndsWith(const std::string& s, const char* p) { const std::string q(p); return s.size() >= q.size() && s.compare(s.size() - q.size(), q.size(), q) == 0; }
/* kept = mirror-k<16 hex>; process = mirror-<process id>, of a second game of one player; gone = one of the two renamed to be deleted: the
   '-' is a '_', so no path in it grows past what Windows can open */
enum { kCopyOther = 0, kCopyKept = 1, kCopyProcess = 2, kCopyGone = 3 };
inline int CopyKindOf(const std::string& name, std::string* tail = 0)
{
    const std::string l = mirrorkeep::LowerAscii(name);
    const bool gone = StartsWith(l, "mirror_");
    if (!gone && !StartsWith(l, "mirror-")) return kCopyOther;
    const std::string t = l.substr(7);
    if (tail != 0) *tail = t;
    const bool kept = t.size() == 17 && t[0] == 'k' && AllOf(t.substr(1), "0123456789abcdef");
    if (!kept && (t.size() > 10 || !AllOf(t, "0123456789"))) return kCopyOther;
    return gone ? (int)kCopyGone : kept ? (int)kCopyKept : (int)kCopyProcess;
}
/* the name a copy is renamed to; "" for anything but a kept or a process copy */
inline std::string GoneNameOf(const std::string& name)
{
    std::string t;
    const int k = CopyKindOf(name, &t);
    return (k == kCopyKept || k == kCopyProcess) ? "mirror_" + t : std::string();
}

/* ---- the file kinds inside a copy ---- */
enum { kFileUnknown = 0, kFileRecord = 1, kFileAreaState = 2, kFileTable = 3, kFileAreas = 4, kFileMark = 5, kFileLock = 6, kFileScratch = 7, kFileSeen = 8 };
inline int FileKindOf(const std::string& name)
{
    const std::string l = mirrorkeep::LowerAscii(name);
    if (l == mirrorkeep::kTableFile) return kFileTable;
    if (l == "areas-kept.txt") return kFileAreas;
    if (l == kMarkFile) return kFileMark;
    if (l == kSeenFile) return kFileSeen;
    if (l == mirrorkeep::kLockFile) return kFileLock;
    if (StartsWith(l, "zone.") && (EndsWith(l, ".zone.area") || EndsWith(l, ".zone.area.tmp"))) return kFileAreaState;
    if (StartsWith(l, "zone.") && EndsWith(l, ".zone.area.rebuild")) return kFileScratch;   /* a rebuild of the plain area file from its state */
    if (StartsWith(l, "zone.") && EndsWith(l, ".zone")) return kFileRecord;
    if (EndsWith(l, ".platoon")) return kFileRecord;
    if (StartsWith(l, "chr.") && EndsWith(l, ".person") && l.size() > 11 && AllOf(l.substr(4, l.size() - 11), "0123456789")) return kFileRecord;
    if ((StartsWith(l, "raidlend-out-") || StartsWith(l, "raidlend-back-")) && EndsWith(l, ".dat")) return kFileScratch;
    if (EndsWith(l, ".tmp"))
    {   /* a write cut off before its rename: <known file>.<process id>.tmp, or the engine's own save tried out */
        const std::string b = l.substr(0, l.size() - 4);
        if (StartsWith(b, "hb.") && EndsWith(b, ".ser") && b.size() > 7 && AllOf(b.substr(3, b.size() - 7), "0123456789")) return kFileScratch;
        const std::string::size_type d = b.find_last_of('.');
        if (d != std::string::npos && AllOf(b.substr(d + 1), "0123456789") && !EndsWith(b.substr(0, d), ".tmp") && FileKindOf(b.substr(0, d)) != kFileUnknown) return kFileScratch;
    }
    return kFileUnknown;   /* *.unreadable, the old area side files, moved-old\, anything another program put there */
}

/* ---- the files beside the copy that hold something not sent yet ---- */
enum { kBesideNo = 0, kBesideWhole = 1, kBesideHelp = 2, kBesideHost = 3 };
/* whole = the file is there only while something waits, so any byte in it counts; help = its "W " lines are the unconfirmed work; host =
   a file only a world server writes: this folder is, or was, a world run here */
inline int BesideKindOf(const std::string& name)
{
    const std::string l = mirrorkeep::LowerAscii(name);
    if (l == "queue.txt" || coopqueue::QueueOwedNumberOf(l) != 0 || l == "placed-held.txt" || StartsWith(l, "research_takes_pending_") || StartsWith(l, "build_handoffs_owed_")) return kBesideWhole;
    if (StartsWith(l, "build_help_owed_")) return kBesideHelp;
    if (EndsWith(l, ".meta") || l == "server.lock" || l == "shared-wastelands-server.log") return kBesideHost;
    return kBesideNo;
}
inline long long HelpOwedLines(const std::string& text)
{
    long long n = 0;
    for (std::string::size_type at = 0; at < text.size(); )
    {
        if (text.compare(at, 2, "W ") == 0) ++n;
        const std::string::size_type lf = text.find('\n', at);
        at = lf == std::string::npos ? text.size() : lf + 1;
    }
    return n;
}

/* ---- the verdict ---- */
struct Facts
{
    int link;            /* 1 = the folder, or one in it that would be touched, is a link or not where it must be */
    int idOk;            /* world.txt names an id and the folder's name ends in its 8 hex */
    int hosted;          /* 1 = a world of this id is or was run on this computer, -1 = that could not be read */
    int present;         /* 1 = the folder this game itself uses */
    int inUse;           /* 1 = another running game has it open */
    int listed;          /* 0 = a folder or file of it could not be read */
    long long unknown;   /* files or folders in a kept copy that are not a known kind */
    long long unsent;    /* things not sent yet, beside the copy and in it */
    int linkDown;        /* 1 = a mark says the last play went on with the link down */
    int copies;          /* kept copies holding more than the empty table a clean-up leaves */
    int marks;           /* of those, the ones with a sign (SignOf) */
    unsigned long long newest;   /* the newest sign's time */
    unsigned long long now;
    int days;
    Facts() : link(0), idOk(0), hosted(0), present(0), inUse(0), listed(1), unknown(0), unsent(0), linkDown(0), copies(0), marks(0), newest(0ULL), now(0ULL), days(kCleanDays) {}
};
enum { kGoes = 0, kKeepLink, kKeepNotOurs, kKeepHosted, kKeepHostUnread, kKeepPresent, kKeepInUse, kKeepUnread, kKeepNoCopy, kKeepUnknown, kKeepNoMark, kKeepFuture,
       kKeepRecent, kKeepUnsent, kKeepLinkDown, kKeepProcessAlive };
inline const char* VerdictText(int v)
{
    switch (v)
    {
    case kGoes: return "GOES: not played for longer than the limit, nothing unsent, not open";
    case kKeepLink: return "kept: a link, or not the expected folder";
    case kKeepNotOurs: return "kept: its world.txt does not name the world its folder name does";
    case kKeepHosted: return "kept: this computer runs or ran this world";
    case kKeepHostUnread: return "kept: a world run on this computer could not be read, so which worlds those are is not known";
    case kKeepPresent: return "kept: this game uses it";
    case kKeepInUse: return "kept: another running game has it open";
    case kKeepUnread: return "kept: a file or folder in it could not be read";
    case kKeepNoCopy: return "no downloaded copy here";
    case kKeepUnknown: return "kept: the copy holds a file this clean-up does not know";
    case kKeepNoMark: return "kept: no readable time of the last play or of the first look in it";
    case kKeepFuture: return "kept: its last play lies in the future of this computer's clock";
    case kKeepRecent: return "kept: played within the limit";
    case kKeepUnsent: return "kept: changes not sent to the world server yet";
    case kKeepLinkDown: return "kept: the last play went on with no link to the world server";
    case kKeepProcessAlive: return "kept: a program with that number is running";
    }
    return "?";
}
/* what stops every delete in the folder; kGoes = nothing does */
inline int DecideFolder(const Facts& f)
{
    if (f.link != 0) return kKeepLink;
    if (f.idOk == 0) return kKeepNotOurs;
    if (f.hosted > 0) return kKeepHosted;
    if (f.hosted < 0) return kKeepHostUnread;
    if (f.present != 0) return kKeepPresent;
    if (f.inUse != 0) return kKeepInUse;
    if (f.listed == 0) return kKeepUnread;
    return kGoes;
}
/* the kept copy (every kept copy of the folder together: two players of one computer may each have one) */
inline int Decide(const Facts& f)
{
    const int d = DecideFolder(f);
    if (d != kGoes) return d;
    if (f.copies <= 0) return kKeepNoCopy;
    if (f.unknown != 0) return kKeepUnknown;
    if (f.marks < f.copies || f.newest == 0ULL) return kKeepNoMark;
    if (f.newest > f.now) return kKeepFuture;
    if (f.days < 0 || f.now - f.newest <= (unsigned long long)f.days * kDayTicks) return kKeepRecent;
    if (f.unsent != 0) return kKeepUnsent;
    if (f.linkDown != 0) return kKeepLinkDown;
    return kGoes;
}
/* what one copy's own files say; a kept copy's go into Facts, a second game's copy is judged by its own */
struct CopyFacts
{
    int sign;                    /* kSign* */
    unsigned long long stamp;
    long long unknown, unsent;
    int linkDown;
    CopyFacts() : sign(kSignNone), stamp(0ULL), unknown(0), unsent(0), linkDown(0) {}
};
/* a second game's copy, named for its process: the same limit and the same checks by its own mark, and its process must be gone */
inline int DecideProcess(const Facts& folder, int alive, const CopyFacts& c)
{
    const int d = DecideFolder(folder);
    if (d != kGoes) return d;
    if (alive != 0) return kKeepProcessAlive;
    Facts f = folder;
    f.copies = 1; f.marks = c.sign != kSignNone ? 1 : 0; f.newest = c.stamp; f.unknown = c.unknown; f.linkDown = c.linkDown;
    f.unsent += c.unsent;   /* what waits beside the copies is the world's, whichever game wrote it */
    return Decide(f);
}
/* a folder renamed at an earlier start and not finished: judged before its rename and read by no game since */
inline int DecideGone(const Facts& f, long long unknown)
{
    if (f.link != 0) return kKeepLink;
    if (f.idOk == 0) return kKeepNotOurs;
    return unknown != 0 ? (int)kKeepUnknown : (int)kGoes;
}
/* whole days since the last play, -1 = not known or in the future */
inline long long AgeDays(unsigned long long played, unsigned long long now) { return (played == 0ULL || played > now) ? -1LL : (long long)((now - played) / kDayTicks); }

}   /* namespace joinedclean */
