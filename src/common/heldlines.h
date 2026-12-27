/* heldlines.h - THE RECENT HELD-BACK LINES, KEPT IN MEMORY FOR A BUG REPORT OR A CRASH.
 *
 * A quiet gate (logbudget.h) writes a key's lines in full while it has full lines left and holds the rest; the held lines of the
 * diagnostic families (RecordedFamily: the list below, the one place it is kept) are also kept here with their time, for the
 * last kWindowMs (5 minutes), in at most kBytes of text and kLines lines. The oldest go first when either is full, and every line
 * that goes is counted (droppedOld: past 5 minutes; droppedRoom: for the memory ceiling). A bug report and the crash handler write
 * the newest of them - at most kSectionMaxBytes, so the section fits whole in one part of the log (logrotate.h) - to the end of
 * this launch's log as one section between a header and a footer line (HeadText, FootText; coop_log.cpp).
 *
 * The record is two rings over memory the caller gives once (Init) and never moves: the text, each line stored as
 * "<prefix><text>\r\n" (a CR or LF inside the text made a space, the text cut at kLineCap characters) and wrapping at the ring's
 * end; and one Entry (time, bytes) per line. Span and Pieces only read, keep every offset inside the rings whatever the fields
 * hold, and allocate nothing - the crash handler calls them, perhaps while another thread is inside Add.
 *
 * PURE: shared with the offline suite. Not thread-safe (the log writer calls Add and Prune under its lock). C++03 (VS2010 v100).
 */
#ifndef SW_HELDLINES_H
#define SW_HELDLINES_H

#include <stddef.h>

namespace swheldlines {

const unsigned int kWindowMs = 300000u;                     /* the last 5 minutes */
const unsigned int kBytes = 8u * 1024u * 1024u;             /* the memory ceiling for the lines' text */
const unsigned int kSectionMaxBytes = 3u * 1024u * 1024u;   /* one written section holds the newest this-many bytes: with its header
                                                               and footer it fits in a fresh 4 MB part of the log */
enum { kLines = 65536, kLineCap = 2048 };

/* The families whose held lines are kept. A family is the text a gate is given ("[NC] window CLOSE"); its tag - the text up to
   and including the first ']' - must be one of these. A held line of any other family is counted, never built or kept. */
inline bool RecordedFamily(const char* family)
{
    static const char* const kTags[] = { "[NC]", "[FLOOR]", "[PUPPET]", "[DECIDE]", "[HIT]", "[DRIFT]", "[WINFLOOR]", "[POSE]", "[KOCOPY]", "[KNOCK]",
                                         "[ATTACK]", "[WOUND]", "[AIM]", "[HAND]", "[XFER]", "[RELEASE]", "[LEAD]", "[DOORREC]", "[BOXOWN]",
                                         "[PARITY]", "[CHARPAR]", "[GROUND]", "[PIECEREC]", "[ZONES]", "[CAMP]",
                                         "[PLAN]", "[PRISON]", "[CAGEREC]", "[ORPHAN]", "[REST]", "[LIFE]", "[CARRYHAND]", "[DOOR]", "[OWN]",
                                         "[UIDKEEP]" };
    if (family == 0 || family[0] != '[') return false;
    size_t n = 1;
    while (family[n] != 0 && family[n] != ']') ++n;
    if (family[n] != ']') return false;
    ++n;
    for (size_t t = 0; t < sizeof(kTags) / sizeof(kTags[0]); ++t)
    {
        const char* k = kTags[t];
        size_t i = 0;
        while (i < n && k[i] == family[i]) ++i;
        if (i == n && k[n] == 0) return true;
    }
    return false;
}

struct Entry { unsigned int atMs; unsigned int len; };   /* one kept line: its time and its bytes in the text ring */

struct Recorder
{
    char* bytes;                 /* the text ring (byteCap bytes) */
    unsigned int byteCap;
    Entry* lines;                /* the line ring (lineCap entries) */
    unsigned int lineCap;
    unsigned int byteHead;       /* the oldest kept line's first byte */
    unsigned int byteUsed;       /* bytes kept */
    unsigned int lineHead;       /* the oldest kept line's entry */
    unsigned int lineCount;      /* lines kept */
    unsigned long long kept;     /* lines handed to Add and kept, all told */
    unsigned long long droppedOld;    /* lines dropped past kWindowMs */
    unsigned long long droppedRoom;   /* lines dropped for the memory ceiling (bytes or lines) */
    unsigned long long cut;           /* lines cut at kLineCap (or at the ring's size) */
};

inline void Init(Recorder* r, char* bytes, unsigned int byteCap, Entry* lines, unsigned int lineCap)
{
    Recorder z = Recorder();
    *r = z;
    r->bytes = bytes; r->byteCap = byteCap; r->lines = lines; r->lineCap = lineCap;
}

inline void DropOldest(Recorder* r)
{
    const Entry e = r->lines[r->lineHead];
    const unsigned int len = e.len > r->byteUsed ? r->byteUsed : e.len;
    r->byteHead = (r->byteHead + len) % r->byteCap;
    r->byteUsed -= len;
    r->lineHead = (r->lineHead + 1) % r->lineCap;
    --r->lineCount;
}

/* Drops the lines older than kWindowMs at nowMs (a line exactly kWindowMs old stays). */
inline void Prune(Recorder* r, unsigned int nowMs)
{
    if (r->bytes == 0 || r->lines == 0 || r->byteCap == 0 || r->lineCap == 0) return;
    while (r->lineCount != 0 && nowMs - r->lines[r->lineHead].atMs > kWindowMs) { DropOldest(r); ++r->droppedOld; }
}

/* Keeps one line, "<prefix><text>\r\n", at nowMs: first the lines past 5 minutes go, then the oldest until it fits. False when
   the record has no memory or the prefix alone does not fit. */
inline bool Add(Recorder* r, unsigned int nowMs, const char* prefix, unsigned int plen, const char* text, unsigned int tlen)
{
    if (r->bytes == 0 || r->lines == 0 || r->byteCap == 0 || r->lineCap == 0) return false;
    if (plen + 2u > r->byteCap) return false;
    bool cut = false;
    if (tlen > (unsigned int)kLineCap) { tlen = (unsigned int)kLineCap; cut = true; }
    if (plen + tlen + 2u > r->byteCap) { tlen = r->byteCap - plen - 2u; cut = true; }
    if (cut) ++r->cut;
    const unsigned int need = plen + tlen + 2u;
    Prune(r, nowMs);
    while (r->lineCount != 0 && (r->byteUsed + need > r->byteCap || r->lineCount >= r->lineCap)) { DropOldest(r); ++r->droppedRoom; }
    if (r->lineCount == 0) { r->byteHead = 0; r->byteUsed = 0; r->lineHead = 0; }
    unsigned int at = (r->byteHead + r->byteUsed) % r->byteCap;
    for (unsigned int i = 0; i < plen; ++i) { r->bytes[at] = prefix[i]; if (++at == r->byteCap) at = 0; }
    for (unsigned int i = 0; i < tlen; ++i)
    {
        const char c = text[i];
        r->bytes[at] = (c == '\r' || c == '\n') ? ' ' : c;
        if (++at == r->byteCap) at = 0;
    }
    r->bytes[at] = '\r'; if (++at == r->byteCap) at = 0;
    r->bytes[at] = '\n';
    Entry& e = r->lines[(r->lineHead + r->lineCount) % r->lineCap];
    e.atMs = nowMs;
    e.len = need;
    ++r->lineCount;
    r->byteUsed += need;
    ++r->kept;
    return true;
}

/* READ ONLY. The lines to write at nowMs: from the oldest line not past 5 minutes, and then only the newest that fit in maxBytes.
   *off / *bytes: where they start in the text ring and how many bytes (they may wrap: Pieces); *lines: how many; *leftOut: lines
   inside the 5 minutes left out for maxBytes. Every field is read once and clamped, so a record changing meanwhile can give a
   torn line but never an offset outside the rings. */
inline void Span(const Recorder* r, unsigned int nowMs, unsigned int maxBytes, unsigned int* off, unsigned int* bytes,
                 unsigned int* lines, unsigned int* leftOut)
{
    *off = 0; *bytes = 0; *lines = 0; *leftOut = 0;
    const unsigned int byteCap = r->byteCap, lineCap = r->lineCap;
    const char* const text = r->bytes;
    const Entry* const ent = r->lines;
    if (text == 0 || ent == 0 || byteCap == 0 || lineCap == 0) return;
    unsigned int count = r->lineCount;
    if (count > lineCap) count = lineCap;
    unsigned int used = r->byteUsed;
    if (used > byteCap) used = byteCap;
    unsigned int head = r->lineHead % lineCap;
    unsigned int at = r->byteHead % byteCap;
    while (count != 0)
    {
        const Entry e = ent[head];
        const bool old = nowMs - e.atMs > kWindowMs;
        if (!old && used <= maxBytes) break;
        if (!old) ++*leftOut;
        if (e.len >= used) { used = 0; count = 0; break; }
        used -= e.len;
        at = (at + e.len % byteCap) % byteCap;
        head = (head + 1) % lineCap;
        --count;
    }
    *off = at; *bytes = used; *lines = count;
}

/* READ ONLY. The span's bytes as at most two pieces of the text ring, in order (*n2 = 0 when it does not wrap). */
inline void Pieces(const Recorder* r, unsigned int off, unsigned int bytes, const char** p1, unsigned int* n1, const char** p2,
                   unsigned int* n2)
{
    *p1 = 0; *n1 = 0; *p2 = 0; *n2 = 0;
    const unsigned int cap = r->byteCap;
    char* const text = r->bytes;
    if (text == 0 || cap == 0) return;
    off %= cap;
    if (bytes > cap) bytes = cap;
    *p1 = text + off;
    *n1 = cap - off < bytes ? cap - off : bytes;
    *p2 = text;
    *n2 = bytes - *n1;
}

/* Text pieces with no C runtime call (the crash handler uses them): each keeps out NUL-ended inside n bytes. */
inline void PutS(char* out, size_t n, size_t* len, const char* s)
{
    if (n == 0) return;
    while (*s != 0 && *len + 1 < n) out[(*len)++] = *s++;
    out[*len] = 0;
}
inline void PutU(char* out, size_t n, size_t* len, unsigned long long v)
{
    char t[24];
    int i = 0;
    do { t[i++] = (char)('0' + (int)(v % 10u)); v /= 10u; } while (v != 0 && i < 24);
    if (n == 0) return;
    while (i > 0 && *len + 1 < n) out[(*len)++] = t[--i];
    out[*len] = 0;
}

/* The section's header line's text (no time, no line end): `when` says what wrote it ("at a bug report", "at a crash"); `lines`,
   `bytes`, `leftOut` from Span; the launch's counts from r; unlocked = written without the log lock. Returns its length. */
inline size_t HeadText(char* out, size_t n, const char* when, unsigned int lines, unsigned int bytes, unsigned int leftOut,
                       const Recorder& r, int unlocked)
{
    size_t len = 0;
    if (n == 0) return 0;
    out[0] = 0;
    PutS(out, n, &len, "==== recent held-back lines (last ");
    PutU(out, n, &len, kWindowMs / 60000u);
    PutS(out, n, &len, " min, ");
    PutS(out, n, &len, when);
    PutS(out, n, &len, "): ");
    PutU(out, n, &len, lines);
    PutS(out, n, &len, lines == 1 ? " line, " : " lines, ");
    PutU(out, n, &len, bytes);
    PutS(out, n, &len, " bytes");
    if (leftOut != 0)
    {
        PutS(out, n, &len, "; ");
        PutU(out, n, &len, leftOut);
        PutS(out, n, &len, " older ones inside the window left out (a section holds the newest ");
        PutU(out, n, &len, kSectionMaxBytes / (1024u * 1024u));
        PutS(out, n, &len, " MB)");
    }
    PutS(out, n, &len, "; this launch: ");
    PutU(out, n, &len, r.kept);
    PutS(out, n, &len, " held-back lines kept in memory, ");
    PutU(out, n, &len, r.droppedOld);
    PutS(out, n, &len, " dropped past the window, ");
    PutU(out, n, &len, r.droppedRoom);
    PutS(out, n, &len, " dropped for the ");
    PutU(out, n, &len, kBytes / (1024u * 1024u));
    PutS(out, n, &len, " MB memory ceiling, ");
    PutU(out, n, &len, r.cut);
    PutS(out, n, &len, " cut at ");
    PutU(out, n, &len, (unsigned long long)kLineCap);
    PutS(out, n, &len, " characters");
    if (unlocked) PutS(out, n, &len, "; written without the log lock - the newest line may be torn");
    PutS(out, n, &len, "; each line below: <sec>.<msec> held: <the line> ====");
    return len;
}

/* The section's footer line's text (no time, no line end). Returns its length. */
inline size_t FootText(char* out, size_t n, unsigned int lines)
{
    size_t len = 0;
    if (n == 0) return 0;
    out[0] = 0;
    PutS(out, n, &len, "==== end of recent held-back lines (");
    PutU(out, n, &len, lines);
    PutS(out, n, &len, lines == 1 ? " line) ====" : " lines) ====");
    return len;
}

}   /* namespace swheldlines */
#endif
