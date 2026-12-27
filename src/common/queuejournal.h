/* src/common/queuejournal.h - B12 (decision 52): THE OUTAGE QUEUE'S TWO DECISIONS, AS PURE ARITHMETIC.
 *
 * Decision 44 stopped this game writing containers, doors and zone files while the notebook process is
 * unreachable, and said so out loud.  Decision 52 keeps the player's move instead of losing it: the write
 * that was refused is written down in a journal file beside the notebook's folder and re-issued when the
 * notebook comes back.  Two things in that road are decisions over small values rather than engine work, so
 * they live here and are swept offline by the same compiler that builds the plugin (src/coop-test).  The
 * plugin and the offline suite CALL these; neither carries a second copy of them (lesson 11).
 *
 * THE CONFLICT RULE.  A replay must LOSE to a record another writer changed during the outage, and the only
 * field that can order two writes is the notebook's own per-record sequence number (STORE-FILE format 7,
 * store protocol 41): writtenAt is whole seconds of wall clock stamped at WRITE time on two separate
 * machines, so a replayed record stamped at replay would always look newer and would silently win the
 * conflict it must lose (read-b12's top risk).  seqSeen is the seq this game last heard for that key; seqNow
 * is the seq in the notebook's index push-down that has just landed.  Equal means nobody wrote since, so the
 * incumbent is this game's own entry and the replay goes ahead; higher means somebody else did, so the entry
 * is dropped, counted and told; LOWER means the notebook has lost history (a restored folder, a wiped index),
 * which is never a licence to replay over it.
 *
 * THE JOURNAL LINE.  One entry per line, tab-separated, so a human can read the file and a corrupt line can
 * be dropped by itself rather than taking the file with it:
 *
 *   q1<TAB><family><TAB><key><TAB><seqSeen><TAB><queuedAtUnix><TAB><payload-hex>
 *
 * <family> is one of the kQueueFamily* numbers; <key> is the RECORD key the conflict is decided against
 * (a box move's key is its sector's zone record, because a box reaches the notebook only inside that record,
 * and a door has no notebook record at all so its key never resolves and its entries always replay);
 * <payload-hex> is the family's own saved write in lowercase hex, two characters per byte, empty for a
 * zero-byte payload.  Parse returns 0 on ANY malformed field - a line is never half-read and never guessed.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for, no C++11 anything.
 */
#ifndef COOP_COMMON_QUEUEJOURNAL_H
#define COOP_COMMON_QUEUEJOURNAL_H

#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace coopqueue {

/* THE THREE FAMILIES THAT HAVE A PAYLOAD TO REPLAY.  Restock is deliberately absent: its write is an engine
   call on a live object that re-reads the shop at call time, there is no payload and there never was one, and
   a skipped restock re-asks on the next update pass - it is self-correcting and so is out of decision 52's
   scope by its own property (read-b12 Q2). */
const int kQueueFamilyBox   = 0;
const int kQueueFamilyDoor  = 1;
const int kQueueFamilyZone  = 2;
const int kQueueFamilyCount = 3;

/* B12-c (review-b12 M-1). WHICH FAMILIES SUPERSEDE PER KEY, AND WHY IT IS A PROPERTY OF THE FAMILY.
   A zone entry is a whole SAVED FILE and a door entry is a whole STATE: only the newest one for a key can
   be right, and keeping the older ones would replay a sector's contents twice and write the state a player
   has since changed. A BOX MOVE IS AN EVENT - remove eight iron plates, then add three - and the second
   does not describe the first, so every box entry is kept in the order it happened. */
inline int QueueFamilySupersedes(int family)
{
    return (family == kQueueFamilyDoor || family == kQueueFamilyZone) ? 1 : 0;
}

/* THE JOURNAL FILE'S LIMIT. It is rewritten whole on every change and a payload is hex-doubled inside it, so one file for a
   long outage would be a growing stall on the main thread. The limit bounds that one file and nothing else: a write that does
   not fit is OWED (QueuePut) - it waits in the same list, in its turn, and is kept in a file of its own. No write is refused
   for want of room. */
const int          kQueueMaxEntries = 256;
const unsigned int kQueueMaxBytes   = 4u * 1024u * 1024u;

inline int QueueFamilyValid(int family)
{
    return (family >= 0 && family < kQueueFamilyCount) ? 1 : 0;
}

/* ============================ THE CONFLICT RULE ============================ */
const int kReplay           = 0;   /* nobody wrote this key since it was queued - re-issue the saved write */
const int kDropNewerWriter  = 1;   /* another writer changed it meanwhile: the entry is lost, and SAID so */
const int kDropUnknown      = 2;   /* the notebook's seq went BACKWARD - it lost history; never replay */

/* hasRecordNow is 0 when the notebook's index holds no record for this key at all, and seqNow is then not
   read: a key with no record is seq 0, so an entry queued against no record (seqSeen 0) replays and an
   entry queued against a real seq finds its record gone and counts as kDropUnknown.
   B12-c (review-b12 M-6). THE TWO EXTRA INPUTS, AND THE HOLE THEY CLOSE. Two entries can name one key -
   a box move is an event and they are all kept - so the FIRST can replay, be accepted and advance the
   notebook's seq, and the SECOND then finds a seq higher than the one it saw and is dropped as a foreign
   writer's when the writer was THIS GAME, one entry earlier. `ownAhead` is set on an entry left in the
   journal behind another entry of the same key that replayed; `ownerIsMe` is whether the notebook's record
   for that key names THIS game's slot. With both, the seq difference is this game's own and the entry
   replays; with ownAhead set and the owner somebody else, a real writer got in and the entry loses exactly
   as before - the mark is never a licence on its own. */
inline int QueueReplayDecide(unsigned long long seqSeen, unsigned long long seqNow, int hasRecordNow,
                             int ownerIsMe, int ownAhead)
{
    const unsigned long long now = (hasRecordNow != 0) ? seqNow : 0ULL;
    if (ownAhead != 0 && ownerIsMe != 0 && now > seqSeen) return kReplay;
    if (now == seqSeen) return kReplay;
    return (now > seqSeen) ? kDropNewerWriter : kDropUnknown;
}

/* ============ B12-b: WHAT A SEQUENCE ECHO IS FOR, AND ITS ONE DECISION ============
   B12 as first built left a hole in its own conflict rule. The notebook stamps seq on every record it
   accepts, but it forwarded a game's own RECORD to the OTHER games unchanged and told the writer nothing -
   so a game's cached seq for a key IT had written was one behind until the next index push-down. A change
   queued later in the same session for that same key then compared a stale seqSeen against the notebook's
   real seq and was dropped as ANOTHER WRITER'S. It was conservative (nothing was ever written over) but it
   was still the player's own move thrown away, which is precisely what decision 52 exists to stop.
   The notebook now ECHOES the stamped number back to the writer, and only to the writer. The decision here
   is the whole of what the receiving game may do with it: a key it knows takes the number, and a key it
   does not know is COUNTED AND IGNORED - the echo carries no payload and may not create a record, because
   a record invented from a number has no position, no owner and no file. */
const int kSeqEchoApply      = 0;   /* this game holds a record for that key: take the number, and nothing else */
const int kSeqEchoUnknownKey = 1;   /* no record here for it - counted and ignored, never created */

inline int QueueSeqEchoDecide(int haveRecordHere)
{
    return (haveRecordHere != 0) ? kSeqEchoApply : kSeqEchoUnknownKey;
}

/* ============ B12-c (review-b12 H-1): A SEQUENCE OF ZERO CARRIES NO INFORMATION ============
   The notebook stamps every record it accepts, so a record that has BEEN accepted never has seq 0. A 0 on
   an arriving RECORD therefore means one of two things and neither is a fact about the record: the message
   came from the SESSION PEER (a game always sends 0 in that field - it may not choose the number that
   orders the folder's writes), or it came from a notebook one build behind. Writing it into this game's
   cached seq would reset the number to nothing and the next queued change for that key would be dropped as
   a foreign writer's - which is review-b12's H-1, measured on the relay's live forward. */
const int kSeqNoteApply       = 0;
const int kSeqNoteZeroIgnored = 1;

inline int QueueSeqNoteDecide(unsigned long long seqIn)
{
    return (seqIn == 0ULL) ? kSeqNoteZeroIgnored : kSeqNoteApply;
}

/* ============================ THE JOURNAL LINE ============================ */
struct QueueEntry
{
    int                family;       /* one of kQueueFamily* */
    std::string        key;          /* the RECORD key the conflict is decided against */
    unsigned long long seqSeen;      /* the seq this game last heard for that key when the write was refused */
    long long          queuedAtUnix; /* wall clock, whole seconds, for the readout only - it decides nothing */
    std::vector<char>  payload;      /* the family's own saved write; may be empty */
    int                ownAhead;     /* B12-c: 1 when an entry of this same key replayed ahead of this one */
    unsigned long long base;         /* T-1429 s2 fold 6: an area save's content version (the world server's seq it was made from) */
    int                hasBase;      /* 1 = base was journaled; 0 = a line from an older build (replayed as base 0) */
    std::vector<long long> sentOwn;        /* T-1391 fold 3: every replay send's stamp of THIS save (oldest first, the last kQueueSentMax) - a
                                              re-send's refusal whose stored copy has one of them is that send's accept; the last names this entry's send */
    std::vector<long long> sentInherited;  /* the send stamps of the saves this one superseded - a refusal naming one of them: the stored copy is
                                              this game's earlier save of the area, so this save is re-based on it and sent again */
    long long          owed;         /* 0 = kept in the journal file; above 0 = the number of the entry's own file (QueueOwedFileName) */
    int                owedDirty;    /* kOwedClean / kOwedNow / kOwedLater: what that file still lacks */
    QueueEntry() : family(-1), seqSeen(0), queuedAtUnix(0), ownAhead(0), base(0), hasBase(0), owed(0), owedDirty(0) {}
};

const int kOwedClean = 0;   /* the own file holds the entry as it is */
const int kOwedNow   = 1;   /* the write itself, or its ownAhead mark, is not in it: written at once */
const int kOwedLater = 2;   /* only its send notes are not: without them a crash means one refused second sending, so they may wait some frames */
const size_t kQueueSentMax = 16;   /* T-1391 fold 3: send stamps kept per list */
inline void QueueSentNote(std::vector<long long>* v, long long stamp)
{
    if (v == 0 || stamp <= 0) return;
    v->push_back(stamp);
    while (v->size() > kQueueSentMax) v->erase(v->begin());
}
inline int QueueSentHas(const std::vector<long long>& v, long long stamp)
{
    if (stamp <= 0) return 0;
    for (size_t i = 0; i < v.size(); ++i) if (v[i] == stamp) return 1;
    return 0;
}
inline char QueueHexDigit(int v)
{
    return (char)((v < 10) ? ('0' + v) : ('a' + (v - 10)));
}

/* -1 for a character that is not a lowercase or uppercase hex digit. */
inline int QueueHexValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

inline void QueueAppendUnsigned(std::string* out, unsigned long long v)
{
    char buf[24];
    int n = 0;
    if (v == 0ULL) { buf[n++] = '0'; }
    while (v != 0ULL) { buf[n++] = (char)('0' + (int)(v % 10ULL)); v /= 10ULL; }
    while (n > 0) { *out += buf[--n]; }
}

/* Digits only, and the whole field or nothing.  An empty field, a sign, a space and a field that overflows
   a u64 are all REFUSED rather than read as a partial number: a seq read short is a conflict decided wrong. */
inline int QueueParseUnsigned(const std::string& f, unsigned long long* out)
{
    if (f.empty() || f.size() > 20) return 0;
    unsigned long long v = 0ULL;
    for (std::string::size_type i = 0; i < f.size(); ++i)
    {
        const char c = f[i];
        if (c < '0' || c > '9') return 0;
        const unsigned long long d = (unsigned long long)(c - '0');
        if (v > (0xFFFFFFFFFFFFFFFFULL - d) / 10ULL) return 0;
        v = v * 10ULL + d;
    }
    *out = v;
    return 1;
}

/* Returns 0 - and writes nothing - for a family this build does not know, an empty key, a key or a field
   carrying a TAB, a CR or an LF (the line is tab-separated and newline-terminated, so such a field would
   split into two fields or two lines and be read back as a different entry), or a negative queuedAtUnix.
   The trailing newline IS included in *out, so a caller concatenates entries and has the file. */
inline int QueueLineFormat(const QueueEntry& e, std::string* out)
{
    if (out == 0) return 0;
    if (QueueFamilyValid(e.family) == 0) return 0;
    if (e.key.empty() || e.queuedAtUnix < 0) return 0;
    for (std::string::size_type i = 0; i < e.key.size(); ++i)
    {
        const char c = e.key[i];
        if (c == '\t' || c == '\r' || c == '\n') return 0;
    }
    std::string s = "q1\t";
    s.reserve(e.key.size() + e.payload.size() * 2 + 128);
    QueueAppendUnsigned(&s, (unsigned long long)e.family);
    s += '\t';
    s += e.key;
    s += '\t';
    QueueAppendUnsigned(&s, e.seqSeen);
    s += '\t';
    QueueAppendUnsigned(&s, (unsigned long long)e.queuedAtUnix);
    s += '\t';
    for (std::vector<char>::size_type b = 0; b < e.payload.size(); ++b)
    {
        const int byte = (int)(unsigned char)e.payload[b];
        s += QueueHexDigit((byte >> 4) & 0x0F);
        s += QueueHexDigit(byte & 0x0F);
    }
    /* B12-c: THE SEVENTH FIELD IS WRITTEN ONLY WHEN IT IS SET. Absent means 0, so a journal written before
       B12-c parses unchanged and the ordinary line does not grow a field that says nothing. */
    if (e.hasBase != 0 || !e.sentOwn.empty() || !e.sentInherited.empty())
    {   /* T-1429 s2 fold 6: "\t<ownAhead>\tb<base>" - eight fields; the b keeps it from ever reading as another field */
        s += (e.ownAhead != 0) ? "\t1\tb" : "\t0\tb";
        QueueAppendUnsigned(&s, e.base);
        if (!e.sentOwn.empty() || !e.sentInherited.empty())
        {   /* T-1391 fold 3: "\ts<own>.<own>..[:<inherited>.<inherited>..]" - nine fields */
            s += "\ts";
            for (size_t i = 0; i < e.sentOwn.size(); ++i) { if (i != 0) s += '.'; QueueAppendUnsigned(&s, (unsigned long long)(e.sentOwn[i] > 0 ? e.sentOwn[i] : 0)); }
            if (!e.sentInherited.empty())
            {
                s += ':';
                for (size_t i = 0; i < e.sentInherited.size(); ++i) { if (i != 0) s += '.'; QueueAppendUnsigned(&s, (unsigned long long)(e.sentInherited[i] > 0 ? e.sentInherited[i] : 0)); }
            }
        }
    }
    else if (e.ownAhead != 0) s += "\t1";
    s += '\n';
    *out = s;
    return 1;
}

/* Returns 0 on ANY malformed field, and *out is then not to be read.  A line with the wrong tag, the wrong
   number of fields, a family this build does not know, an empty key, a non-numeric seq or time, or a hex
   payload of odd length or with a non-hex character is one dropped and counted entry, never a guess.
   A trailing CR is stripped from the payload field, so a journal that has been through a text-mode round
   trip on one machine still parses on the other. */
inline int QueueLineParse(const std::string& line, QueueEntry* out)
{
    if (out == 0) return 0;
    std::vector<std::string> f;
    std::string::size_type at = 0;
    while (at <= line.size())
    {
        const std::string::size_type t = line.find('\t', at);
        if (t == std::string::npos) { f.push_back(line.substr(at)); break; }
        f.push_back(line.substr(at, t - at));
        at = t + 1;
    }
    if (f.size() != 6 && f.size() != 7 && f.size() != 8 && f.size() != 9) return 0;   /* T-1391 fold 2: nine with the replay send stamps */   /* B12-c: six fields, or seven with ownAhead; fold 6: eight with the base */
    if (f[0] != "q1") return 0;
    {
        std::string& p = f[f.size() - 1];
        while (!p.empty() && (p[p.size() - 1] == '\r' || p[p.size() - 1] == '\n')) p.erase(p.size() - 1);
    }
    int ownAhead = 0, hasBase = 0;
    unsigned long long base = 0ULL;
    std::vector<long long> sentOwn, sentInherited;
    if (f.size() == 9)
    {   /* T-1391 fold 3: s<own list>[:<inherited list>], each a '.'-joined list of stamps (either may be empty, not both) */
        if (f[8].size() < 2 || f[8][0] != 's') return 0;
        const std::string body = f[8].substr(1);
        const std::string::size_type colon = body.find(':');
        for (int part = 0; part < 2; ++part)
        {
            const std::string lst = part == 0 ? body.substr(0, colon) : (colon == std::string::npos ? std::string() : body.substr(colon + 1));
            if (part == 1 && colon != std::string::npos && lst.empty()) return 0;
            std::string::size_type a = 0;
            while (!lst.empty() && a <= lst.size())
            {
                const std::string::size_type d = lst.find('.', a);
                const std::string one = lst.substr(a, d == std::string::npos ? std::string::npos : d - a);
                unsigned long long v = 0ULL;
                if (QueueParseUnsigned(one, &v) == 0 || v == 0ULL || v > 0x7FFFFFFFFFFFFFFFULL) return 0;
                QueueSentNote(part == 0 ? &sentOwn : &sentInherited, (long long)v);
                if (d == std::string::npos) break;
                a = d + 1;
            }
        }
        if (sentOwn.empty() && sentInherited.empty()) return 0;
    }
    if (f.size() >= 8)
    {
        if (f[7].size() < 2 || f[7][0] != 'b' || QueueParseUnsigned(f[7].substr(1), &base) == 0) return 0;
        hasBase = 1;
    }
    if (f.size() >= 7)
    {
        if (f[6] == "1") ownAhead = 1;
        else if (f[6] != "0") return 0;   /* anything else is a line this build does not understand */
    }
    unsigned long long fam = 0ULL, seq = 0ULL, when = 0ULL;
    if (QueueParseUnsigned(f[1], &fam) == 0) return 0;
    if (QueueFamilyValid((int)fam) == 0) return 0;
    if (f[2].empty()) return 0;
    if (QueueParseUnsigned(f[3], &seq) == 0) return 0;
    if (QueueParseUnsigned(f[4], &when) == 0) return 0;
    if (when > 0x7FFFFFFFFFFFFFFFULL) return 0;
    if ((f[5].size() % 2) != 0) return 0;
    QueueEntry e;
    e.payload.reserve(f[5].size() / 2);
    for (std::string::size_type i = 0; i + 1 < f[5].size(); i += 2)
    {
        const int hi = QueueHexValue(f[5][i]);
        const int lo = QueueHexValue(f[5][i + 1]);
        if (hi < 0 || lo < 0) return 0;
        e.payload.push_back((char)(unsigned char)((hi << 4) | lo));
    }
    e.family = (int)fam;
    e.key = f[2];
    e.seqSeen = seq;
    e.queuedAtUnix = (long long)when;
    e.ownAhead = ownAhead; e.base = base; e.hasBase = hasBase;
    e.sentOwn = sentOwn; e.sentInherited = sentInherited;
    *out = e;
    return 1;
}

/* THE OWED WRITES. The owed entries are always the newest ones of the list, and their files' numbers rise in the order they were
   made: read back, the journal's lines and then the own files by number give the list in the order it had. An owed entry never
   moves into the journal file, so a crash between two files cannot give one box move twice. */
inline std::string QueueOwedFileName(long long n)
{
    std::string s = "owed-write-";
    QueueAppendUnsigned(&s, (unsigned long long)(n > 0 ? n : 0));
    return s + ".txt";
}
/* the number in such a name; 0 = not one */
inline long long QueueOwedNumberOf(const std::string& name)
{
    const std::string head = "owed-write-", tail = ".txt";
    if (name.size() <= head.size() + tail.size() || name.size() > head.size() + tail.size() + 18) return 0;
    if (name.compare(0, head.size(), head) != 0 || name.compare(name.size() - tail.size(), tail.size(), tail) != 0) return 0;
    unsigned long long v = 0ULL;
    if (QueueParseUnsigned(name.substr(head.size(), name.size() - head.size() - tail.size()), &v) == 0) return 0;
    return QueueOwedFileName((long long)v) == name ? (long long)v : 0;
}
/* the own files among a folder's names, oldest first */
inline std::vector<long long> QueueOwedNumbers(const std::vector<std::string>& names)
{
    std::vector<long long> out;
    for (size_t i = 0; i < names.size(); ++i) { const long long n = QueueOwedNumberOf(names[i]); if (n > 0) out.push_back(n); }
    std::sort(out.begin(), out.end());
    return out;
}
inline long long QueueOwedCount(const std::vector<QueueEntry>& list)
{
    long long n = 0;
    for (size_t i = 0; i < list.size(); ++i) if (list[i].owed > 0) ++n;
    return n;
}
/* an entry changed after it was put: its own file is written again - at once, or (send notes only) in one of the next frames */
inline void QueueChanged(QueueEntry* e) { if (e->owed > 0) e->owedDirty = kOwedNow; }
inline void QueueNoted(QueueEntry* e) { if (e->owed > 0 && e->owedDirty == kOwedClean) e->owedDirty = kOwedLater; }
/* two entries change places; no content is copied */
inline void QueueSwap(QueueEntry* a, QueueEntry* b)
{
    std::swap(a->family, b->family); a->key.swap(b->key); std::swap(a->seqSeen, b->seqSeen); std::swap(a->queuedAtUnix, b->queuedAtUnix);
    a->payload.swap(b->payload); std::swap(a->ownAhead, b->ownAhead); std::swap(a->base, b->base); std::swap(a->hasBase, b->hasBase);
    a->sentOwn.swap(b->sentOwn); a->sentInherited.swap(b->sentInherited); std::swap(a->owed, b->owed); std::swap(a->owedDirty, b->owedDirty);
}
/* the marked entries leave the list, the others keep their order; an entry past the marks (put while they were made) stays */
inline void QueueDropMarked(std::vector<QueueEntry>* list, const std::vector<char>& gone)
{
    size_t to = 0;
    for (size_t i = 0; i < list->size(); ++i)
    {
        if (i < gone.size() && gone[i] != 0) continue;
        if (to != i) QueueSwap(&(*list)[to], &(*list)[i]);
        ++to;
    }
    while (list->size() > to) list->pop_back();
}
/* the own files on the disk whose entry has left the list, oldest first */
inline std::vector<long long> QueueOwedGone(const std::vector<QueueEntry>& list, const std::set<long long>& files)
{
    std::set<long long> held;
    for (size_t i = 0; i < list.size(); ++i) if (list[i].owed > 0) held.insert(list[i].owed);
    std::vector<long long> out;
    for (std::set<long long>::const_iterator f = files.begin(); f != files.end(); ++f) if (held.count(*f) == 0) out.push_back(*f);
    return out;
}
/* THE JOURNAL NAMES THEM in its first line until they are deleted, "w1<TAB>1-40<TAB>57-57": the journal is replaced in one step and the
   files go some per frame, so a game that ends in between must not read a write that has gone out as one that waits. "" = none. */
inline std::string QueueGivenFormat(const std::vector<long long>& numbers)
{
    std::string s;
    for (size_t i = 0; i < numbers.size(); )
    {
        size_t z = i;
        while (z + 1 < numbers.size() && numbers[z + 1] == numbers[z] + 1) ++z;
        s += s.empty() ? "w1\t" : "\t";
        QueueAppendUnsigned(&s, (unsigned long long)numbers[i]); s += '-'; QueueAppendUnsigned(&s, (unsigned long long)numbers[z]);
        i = z + 1;
    }
    return s.empty() ? s : s + "\n";
}
inline int QueueGivenIs(const std::string& line) { return line.compare(0, 3, "w1\t") == 0 ? 1 : 0; }
/* that line of a journal, with its end; "" = it has none */
inline std::string QueueGivenLine(const std::vector<char>& journal)
{
    if (journal.size() < 3 || journal[0] != 'w' || journal[1] != '1' || journal[2] != '\t') return std::string();
    const std::vector<char>::const_iterator nl = std::find(journal.begin(), journal.end(), '\n');
    return nl == journal.end() ? std::string() : std::string(journal.begin(), nl + 1);
}
typedef std::vector<std::pair<long long, long long> > QueueGivenList;
/* its ranges; a field that does not read ends them */
inline QueueGivenList QueueGivenParse(const std::string& line)
{
    QueueGivenList out;
    std::string::size_type at = 3;
    while (QueueGivenIs(line) != 0 && at < line.size())
    {
        const std::string::size_type t = line.find_first_of("\t\r\n", at), end = t == std::string::npos ? line.size() : t;
        const std::string f = line.substr(at, end - at);
        const std::string::size_type d = f.find('-');
        unsigned long long a = 0ULL, b = 0ULL;
        if (d == std::string::npos || QueueParseUnsigned(f.substr(0, d), &a) == 0 || QueueParseUnsigned(f.substr(d + 1), &b) == 0 || a == 0ULL || b < a || b > 0x7FFFFFFFFFFFFFFFULL) break;
        out.push_back(std::make_pair((long long)a, (long long)b));
        if (t == std::string::npos || line[t] != '\t') break;
        at = t + 1;
    }
    return out;
}
inline int QueueGivenHas(const QueueGivenList& g, long long n)
{
    for (size_t i = 0; i < g.size(); ++i) if (n >= g[i].first && n <= g[i].second) return 1;
    return 0;
}
/* ONE FRAME'S SHARE of the work on the own files that can wait: send notes written again (whole files), files deleted. At most
   kOwedFrameFiles files, and at most kOwedFrameBytes of writes unless one file alone is larger. more = 1: the next frame goes on. */
const size_t kOwedFrameFiles = 32;
const unsigned long long kOwedFrameBytes = 1024ULL * 1024ULL;
struct QueueStep { std::vector<size_t> write; std::vector<long long> remove; int more; QueueStep() : more(0) {} };
inline void QueueOwedStep(const std::vector<QueueEntry>& list, const std::vector<long long>& gone, QueueStep* s)
{
    size_t files = 0; unsigned long long bytes = 0ULL;
    for (size_t i = 0; i < list.size(); ++i)
    {
        if (list[i].owed <= 0 || list[i].owedDirty != kOwedLater) continue;
        if (files >= kOwedFrameFiles || (files > 0 && bytes + (unsigned long long)list[i].payload.size() > kOwedFrameBytes)) { s->more = 1; break; }
        s->write.push_back(i); ++files; bytes += (unsigned long long)list[i].payload.size();
    }
    for (size_t i = 0; i < gone.size(); ++i)
    {
        if (files >= kOwedFrameFiles) { s->more = 1; break; }
        s->remove.push_back(gone[i]); ++files;
    }
}
/* THE TIME OF ONE RESEND: `frame` gathers the seconds spent on the list within a frame; a frame with none is not counted */
struct QueueResend { long long entries, bytes, frames; double frame, longest, all; QueueResend() : entries(0), bytes(0), frames(0), frame(0.0), longest(0.0), all(0.0) {} };
/* once a frame; busy = an answer, or work on the own files, is still to come. 1 = the resend is over and is to be said */
inline int QueueResendFrame(QueueResend* r, int busy)
{
    if (r->entries != 0 && r->frame > 0.0) { ++r->frames; r->all += r->frame; if (r->frame > r->longest) r->longest = r->frame; }
    r->frame = 0.0;
    return (r->entries != 0 && busy == 0) ? 1 : 0;
}
/* where the entry stands that a new one of this family and key replaces; list.size() = none (a box move replaces nothing) */
inline size_t QueueFindState(const std::vector<QueueEntry>& list, int family, const std::string& key)
{
    if (QueueFamilySupersedes(family) == 0) return list.size();
    for (size_t i = 0; i < list.size(); ++i) if (list[i].family == family && list[i].key == key) return i;
    return list.size();
}
/* ONE WRITE INTO THE LIST; returns where it stands. A newer state of a door or an area takes the place, the ownAhead mark and the
   file of the one it replaces, and that one's send stamps (if the world server stored one of those sends, this save builds on it).
   Anything else goes to the end: into the journal file while it fits there and nothing is owed yet, else owed under the next number. */
inline size_t QueuePut(std::vector<QueueEntry>* list, const QueueEntry& e, int maxEntries, unsigned int maxBytes, long long* nextOwed, int* superseded)
{
    *superseded = 0;
    const size_t at = QueueFindState(*list, e.family, e.key);
    if (at < list->size())
    {
        QueueEntry& old = (*list)[at];
        QueueEntry m = e;
        if (old.ownAhead != 0) m.ownAhead = old.ownAhead;
        m.sentInherited = old.sentInherited;
        for (size_t k = 0; k < old.sentOwn.size(); ++k) QueueSentNote(&m.sentInherited, old.sentOwn[k]);
        for (size_t k = 0; k < e.sentInherited.size(); ++k) if (QueueSentHas(m.sentInherited, e.sentInherited[k]) == 0) QueueSentNote(&m.sentInherited, e.sentInherited[k]);
        m.owed = old.owed; m.owedDirty = old.owed > 0 ? kOwedNow : kOwedClean;
        old = m;
        *superseded = 1;
        return at;
    }
    int entries = 0, owed = 0;
    unsigned long long held = 0ULL;
    for (size_t i = 0; i < list->size(); ++i)
    {
        if ((*list)[i].owed > 0) { owed = 1; break; }
        ++entries; held += (unsigned long long)(*list)[i].payload.size();
    }
    if (owed == 0 && (entries >= maxEntries || held + (unsigned long long)e.payload.size() > (unsigned long long)maxBytes)) owed = 1;
    list->push_back(e);
    list->back().owed = owed != 0 ? (*nextOwed)++ : 0;
    list->back().owedDirty = owed != 0 ? kOwedNow : kOwedClean;
    return list->size() - 1;
}
/* AT THE LOAD: the entries of the own files (oldest first, their numbers set) behind the journal's. A state the journal also holds is
   the same write, moved there by a merge that a crash cut short: the newer content stays, in the journal; returns how many of these. */
inline long long QueueJoinOwed(std::vector<QueueEntry>* list, const std::vector<QueueEntry>& own)
{
    long long joined = 0, none = 0; int sup = 0;
    for (size_t i = 0; i < own.size(); ++i)
    {
        const size_t at = QueueFindState(*list, own[i].family, own[i].key);
        if (at == list->size()) { list->push_back(own[i]); continue; }
        ++joined;
        if (own[i].queuedAtUnix >= (*list)[at].queuedAtUnix) (void)QueuePut(list, own[i], 0, 0u, &none, &sup);
    }
    return joined;
}

/* T-490 J0: TWO JOURNALS OF ONE WORLD MADE ONE. The journal replays in file order, and QueueLoad lets a later entry of a superseding
   family (door, zone) replace the earlier one for its key in place. So the OLDER journal's entries come first and the newer journal's
   after them, a newer superseding entry replacing the older one for its key in place (keeping its ownAhead fact) - the same rule
   QueueLoad applies to entries held before the index read. *superseded counts the replaced entries. */
inline std::vector<QueueEntry> QueueMergeOlderFirst(const std::vector<QueueEntry>& older, const std::vector<QueueEntry>& newer, long long* superseded)
{
    std::vector<QueueEntry> out(older);
    long long sup = 0;
    for (size_t h = 0; h < newer.size(); ++h)
    {
        bool replaced = false;
        if (QueueFamilySupersedes(newer[h].family) != 0)
        {
            for (size_t k = 0; k < out.size(); ++k)
            {
                if (out[k].family != newer[h].family || out[k].key != newer[h].key) continue;
                QueueEntry m = newer[h];
                if (out[k].ownAhead != 0) m.ownAhead = out[k].ownAhead;
                m.owed = out[k].owed; m.owedDirty = out[k].owed > 0 ? kOwedNow : kOwedClean;   /* it is kept where the one it replaces was */
                out[k] = m; ++sup; replaced = true;
                break;
            }
        }
        if (!replaced) out.push_back(newer[h]);
    }
    if (superseded != 0) *superseded = sup;
    return out;
}

/* T-1391 (F1565; manager design B, 2026-11-20): AN AREA SAVE IN THE JOURNAL IS REPLAYED AS A VERSION-CHECKED WRITE. It is sent with
   the base it was made from (the world's copy's seq) and the world server judges it; nothing here asks whether this game holds the area
   or has it loaded (the replay used to drop an entry on a 'not loaded here' answered while the engine was still loading the areas). The
   entry stays in the journal until the world server answers: taken (its seq echo carrying this send's stamp) - this game's mirror copy
   is written then and the entry leaves; refused (staleBase / not the holder / the creation lease / not newer) - dropped and said with
   that reason; a send that could not go out, or a link lost before the answer - kept and sent again at the next link. The answer
   numbers 1-4 are areafresh::RecRefusalOf's. */
const int kZrAnsAccepted = 0, kZrAnsStaleBase = 1, kZrAnsNotHolder = 2, kZrAnsLease = 3, kZrAnsNotNewer = 4, kZrAnsSendFailed = 5, kZrAnsLinkLost = 6, kZrAnsWriteFailed = 7;   /* 7: the world server could not store it (fold 2) - kept for the next link */
const int kZrActCommit = 0;   /* taken: the mirror copy is written after the accept, the entry leaves the journal */
const int kZrActDrop   = 1;   /* refused by the world server: dropped and said with its reason */
const int kZrActKeep   = 2;   /* no answer on this link: stays, sent again at the next link */
const int kZrActRebase = 3;   /* fold 3: the stored copy is this game's earlier (superseded) save of the area - re-based on its seq and sent again */
inline int ZoneReplayAnswerAct(int ans)
{
    if (ans == kZrAnsAccepted) return kZrActCommit;
    if (ans == kZrAnsStaleBase || ans == kZrAnsNotHolder || ans == kZrAnsLease || ans == kZrAnsNotNewer) return kZrActDrop;
    return kZrActKeep;
}
/* an area's oldest queued save is sent when the link is up, no send of that area waits for its answer on this link and its send has not
   failed on this link. There is no area-loaded or holder input on purpose: the world server judges. */
inline int ZoneReplaySendDecide(int linkUp, int areaWaiting, int failedThisLink)
{
    return (linkUp != 0 && areaWaiting == 0 && failedThisLink == 0) ? 1 : 0;
}
/* the load (held under the loading screen) waits while any queued area save is unanswered on this link and its send has not failed on it */
inline int ZoneReplayHoldDecide(int unansweredNotFailed) { return unansweredNotFailed > 0 ? 1 : 0; }
/* T-1391 fold 2 (review of 2ab363d9c): THE ANSWER JUDGED AGAINST THE SEND IT ANSWERS. Every answer - the seq echo and each refusal - carries
   the stamp of the upload it answers, and only this link's send with that stamp is answered by it (S1). A staleBase / not-newer refusal
   whose stored copy has this entry's EARLIER send's stamp is that earlier send's accept (its echo was lost: a link lost, a crash) - taken
   with the stored copy's stamp and seq (S3). The world server's failed disk write keeps the entry for the next link (S2). A taken copy
   older than the mirror's present copy is not written over it (S4). */
struct ZrSent { long long stamp; unsigned long long base; long link; std::vector<long long> prevOwn, prevInherited; ZrSent() : stamp(0), base(0ULL), link(0) {} };   /* fold 3: every earlier send of this save, and of the saves it superseded */
struct ZrAnswer { int ans; long long uploadStamp; int hasStamp; long long storedStamp; unsigned long long seq; ZrAnswer() : ans(-1), uploadStamp(0), hasStamp(0), storedStamp(0), seq(0ULL) {} };   /* seq: the echo's (accept) or the stored copy's (refusal) */
struct ZrVerdict { int matched, act, recast, writeMirror, failedThisLink; long long commitStamp; unsigned long long commitSeq; ZrVerdict() : matched(0), act(2), recast(-1), writeMirror(0), failedThisLink(0), commitStamp(0), commitSeq(0ULL) {} };
inline ZrVerdict ZoneReplayJudge(int haveSent, const ZrSent& s, long linkNow, const ZrAnswer& a, long long mirrorWrittenAt)
{
    ZrVerdict v;
    if (haveSent == 0 || s.link != linkNow || a.hasStamp == 0 || a.uploadStamp != s.stamp) return v;
    v.matched = 1;
    int ans = a.ans;
    const int ourCopy = (ans == kZrAnsStaleBase || ans == kZrAnsNotNewer) && a.storedStamp > 0 ? 1 : 0;
    if (ourCopy != 0 && QueueSentHas(s.prevOwn, a.storedStamp) != 0)
    { ans = kZrAnsAccepted; v.commitStamp = a.storedStamp; v.commitSeq = a.seq; }
    else if (ourCopy != 0 && QueueSentHas(s.prevInherited, a.storedStamp) != 0)
    {   /* fold 3 (S3 gap b): an earlier save this one superseded is the stored copy - this one builds on it */
        v.recast = ans; v.act = kZrActRebase; v.commitSeq = a.seq; v.commitStamp = a.storedStamp;
        return v;
    }
    else if (ans == kZrAnsAccepted) { v.commitStamp = s.stamp; v.commitSeq = a.seq; }
    v.recast = ans;
    v.failedThisLink = (ans == kZrAnsWriteFailed) ? 1 : 0;
    v.act = ZoneReplayAnswerAct(ans);
    if (v.act == kZrActCommit) v.writeMirror = (mirrorWrittenAt > v.commitStamp) ? 0 : 1;
    return v;
}
/* a seq echo answers this replay's send only when it carries the send's stamp (an echo of another write of the area does not) */
inline int ZoneReplayEchoIsOurs(int sentWaiting, long long sentStamp, int echoHasStamp, long long echoStamp)
{
    return (sentWaiting != 0 && echoHasStamp != 0 && echoStamp == sentStamp) ? 1 : 0;
}

}   /* namespace coopqueue */

#endif
