/* logbudget.h - QUIET LOGGING FOR THE RELEASE BUILD, and the drift digest's disagreement test.
 *
 * A line that repeats (one per sword-state change, one per copied character every 15 s, ...) costs a player's log most of its
 * size and says little after its first few. Such a line goes through a Gate: each key has up to kFullLines full lines, and one
 * comes back every kRefillMs (kFullLines a minute) on the gate's own clock (the caller's nowMs), so a busy key writes about
 * kFullLines lines a minute in full and a key that went quiet writes its next kFullLines in full again. A line with no full line
 * left is held: counted and, at most once per kCountGapMs, one count line says how many were not written. A key is one family of
 * lines (key 0) or one thing inside it (a group name, a world id: KeyOf). The DEV build writes every SW_QUIETLOG line; SW_RATELOG
 * lines go through the gate in both builds (coop_log.h).
 *
 * Pass(gate, key, nowMs, &held, &spanMs): true = write this line in full. When *held is not 0, the caller writes ONE count line
 * now, before the line itself when that is written: *held lines of this key were not written in the last *spanMs milliseconds,
 * counted from the first of them (a held line being judged is one of them). PassEx also sets *refilled to 1 for a full line past
 * the key's first kFullLines (one the refill gave back). A Gate is plain zeroed data (a static one needs no constructor); it holds
 * kMaxKeys keys at once. A new key on a full table takes over only a slot whose key wrote its last full line at least
 * kCountGapMs ago (by then it would have its kFullLines back anyway, so its return as a new key writes no more than it would
 * have): first one with nothing held, else the one whose key wrote last longest ago - that key's held count is handed out first
 * (Gone) so its count line is written before the slot changes hands. When no slot qualifies the new key shares the gate's one
 * overflow slot (key 0, named kOverflowName, its own kFullLines and count) - never fresh full lines of its own, so subjects
 * taking turns on a full table cannot flood the log. Each key keeps the words of its first line's keyText (cut to kNameBytes) so
 * a count line written later (a flush, a hand-over) names it. Not thread-safe: two threads on one Gate can only miscount.
 *
 * TakeHeld: a flush. Held counts are otherwise written only when a later line of the same key arrives a minute on, so a key that
 * goes quiet would never say how many of its lines were held; a periodic flush and one before a bug report is packed or the game
 * exits write every key's count since its last line (coop_log.h QuietLogFlush).
 *
 * DriftDisagrees: the release build's [DRIFT] drift line is written only for a copied character whose copy disagrees with what its
 * owner last sent - its live distance from the owner's last streamed position is past the distance at which the drive starts
 * correcting a copy, on kDriftHoldChecks checks in a row (one check taken mid-stride does not count), or dead here and alive by
 * the owner's word (or the reverse). A drift that cannot be read (-1) is not a disagreement and ends a run of far checks.
 *
 * PURE: shared with the offline suite. C++03 (VS2010 v100).
 */
#ifndef SW_LOGBUDGET_H
#define SW_LOGBUDGET_H

namespace swlogbudget {

/* kMaxKeys 256 and kNameBytes 32: a Slot is 80 bytes, a Gate about 20.6 KB; the plugin's ~86 static gates about 1.8 MB */
enum { kFullLines = 5, kMaxKeys = 256, kNameBytes = 32 };
const char kOverflowName[] = "other subjects";
const char kUidMark = '\x01';   /* a keyText that starts with it: the key is a character's uid (coop_log.h SW_UIDKEY) */
const unsigned int kCountGapMs = 60000u;   /* one count line per minute per key, at most */
const unsigned int kRefillMs = kCountGapMs / (unsigned int)kFullLines;   /* one full line back per 12 s: kFullLines a minute */

struct Slot
{
    unsigned long long key;
    unsigned int shown;    /* lines written in full, all told */
    unsigned int held;     /* lines not written since the last count line */
    unsigned int since;    /* when the first of the `held` lines came */
    unsigned int fillAt;   /* the gate's clock up to which full lines were given back */
    unsigned int last;     /* the gate's clock at this key's last line */
    unsigned int lastFull; /* the gate's clock at this key's last full line */
    int tokens;            /* full lines this key may write now: 0 .. kFullLines */
    int used;
    int uid;               /* 1: the key is a character's uid (its count lines say uid=<decimal>) */
    char name[kNameBytes]; /* the key's words for its count lines: its first line's keyText, cut to fit; "" = none */
};
/* A slot handed to a new key while its old key held lines: the old key, its held count and the span since the first of them */
struct Gone
{
    unsigned long long key;
    unsigned int held;     /* 0 = nothing to say */
    unsigned int spanMs;
    int uid;
    char name[kNameBytes];
};
/* record: the recent-lines record's word on this gate's family, kept by coop_log.cpp (0 = not asked yet, 1 = kept, 2 = not) */
struct Gate { Slot slots[kMaxKeys]; Slot overflow; int record; };

inline void CopyName(char* to, const char* from)
{
    unsigned int i = 0;
    if (from != 0) for (; from[i] != 0 && i + 1 < (unsigned int)kNameBytes; ++i) to[i] = from[i];
    to[i] = 0;
}

/* A slot started for `key` as new: kFullLines full lines at nowMs, nothing held, named by `name` (kUidMark first: a uid). */
inline void StartSlot(Slot* s, unsigned long long key, const char* name, unsigned int nowMs)
{
    s->used = 1; s->key = key; s->shown = 0; s->held = 0; s->since = nowMs; s->fillAt = nowMs; s->tokens = kFullLines;
    s->last = nowMs; s->lastFull = nowMs;
    s->uid = (name != 0 && name[0] == kUidMark) ? 1 : 0;
    CopyName(s->name, s->uid ? 0 : name);
}

/* A key's slot; a key seen for the first time starts as new (StartSlot). On a full table only a slot whose last full line is at
   least kCountGapMs old is taken over: first one with nothing held, else the one whose key wrote last longest ago - its held
   count goes to *gone (gone->held 0: nothing held; a caller with no gone loses that count). No such slot: the gate's overflow
   slot, shared by every key that found no slot. */
inline Slot* SlotFor(Gate* g, unsigned long long key, unsigned int nowMs, const char* name = 0, Gone* gone = 0)
{
    if (gone != 0) gone->held = 0;
    for (int i = 0; i < (int)kMaxKeys; ++i) if (g->slots[i].used && g->slots[i].key == key) return &g->slots[i];
    for (int i = 0; i < (int)kMaxKeys; ++i)
        if (!g->slots[i].used) { StartSlot(&g->slots[i], key, name, nowMs); return &g->slots[i]; }
    int pick = -1;
    unsigned int age = 0;
    for (int i = 0; i < (int)kMaxKeys; ++i)
    {
        Slot* s = &g->slots[i];
        if (nowMs - s->lastFull < kCountGapMs) continue;
        if (s->held == 0) { StartSlot(s, key, name, nowMs); return s; }
        if (pick < 0 || nowMs - s->last > age) { age = nowMs - s->last; pick = i; }
    }
    if (pick < 0)
    {
        if (!g->overflow.used) StartSlot(&g->overflow, 0, kOverflowName, nowMs);
        return &g->overflow;
    }
    Slot* s = &g->slots[pick];
    if (gone != 0 && s->held != 0)
    {
        gone->key = s->key; gone->held = s->held; gone->spanMs = nowMs - s->since; gone->uid = s->uid;
        CopyName(gone->name, s->name);
    }
    StartSlot(s, key, name, nowMs);
    return s;
}

/* The full lines given back since s->fillAt: one per kRefillMs, up to kFullLines; time spent full is not saved up. */
inline void Refill(Slot* s, unsigned int nowMs)
{
    if (s->tokens < 0) s->tokens = 0;   /* two threads on one gate can take one line too many */
    if (s->tokens >= (int)kFullLines) { s->tokens = kFullLines; s->fillAt = nowMs; return; }
    const unsigned int gone = nowMs - s->fillAt;
    if (gone < kRefillMs) return;
    const unsigned int add = gone / kRefillMs;
    if (add >= (unsigned int)(kFullLines - s->tokens)) { s->tokens = kFullLines; s->fillAt = nowMs; return; }
    s->tokens += (int)add;
    s->fillAt += add * kRefillMs;
}

/* name / gone: SlotFor's (the key's words for a new slot; the held count of a slot handed over to this key). */
inline bool PassEx(Gate* g, unsigned long long key, unsigned int nowMs, unsigned int* held, unsigned int* spanMs, int* refilled,
                   const char* name = 0, Gone* gone = 0, const Slot** used = 0)
{
    *held = 0; *spanMs = 0;
    if (refilled != 0) *refilled = 0;
    Slot* s = SlotFor(g, key, nowMs, name, gone);
    if (used != 0) *used = s;   /* the slot that counted: the overflow slot's count is its own ('other subjects'), not the caller's */
    Refill(s, nowMs);
    s->last = nowMs;
    const bool full = s->tokens > 0;
    if (full)
    {
        --s->tokens;
        ++s->shown;
        s->lastFull = nowMs;
        if (refilled != 0 && s->shown > (unsigned int)kFullLines) *refilled = 1;
    }
    else if (s->held++ == 0) s->since = nowMs;
    if (s->held != 0 && nowMs - s->since >= kCountGapMs) { *held = s->held; *spanMs = nowMs - s->since; s->held = 0; s->since = nowMs; }
    return full;
}

inline bool Pass(Gate* g, unsigned long long key, unsigned int nowMs, unsigned int* held, unsigned int* spanMs)
{
    return PassEx(g, key, nowMs, held, spanMs, 0);
}

/* A text key (a group name): FNV-1a, 64 bits; a null or empty text is key 0. */
inline unsigned long long KeyOf(const char* text)
{
    if (text == 0 || text[0] == 0) return 0;
    unsigned long long h = 1469598103934665603ull;
    for (const unsigned char* p = (const unsigned char*)text; *p; ++p) { h ^= *p; h *= 1099511628211ull; }
    return h == 0 ? 1 : h;
}

/* A subject key read from a line's text, for a site whose helper is handed only the text: the word right after the first
   `field` in `text` ("uid=" in "carry carrier uid=123 body uid=9" gives "123"). A field that starts with a letter, digit or
   underscore counts only at the start of a word ("id=" is not found inside "uid="). A word that starts with a quote runs to the
   closing quote ("camp " in "camp 'Hub ruins' built" gives "Hub ruins"); any other word ends at a space, quote, comma, bracket,
   semicolon or colon. Returns the word's KeyOf and puts the word in name (cap bytes, cut to fit); 0 and an empty name when the
   field is not in the text or no word follows it. */
inline bool IsWordChar(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'; }

inline unsigned long long KeyAfter(const char* text, const char* field, char* name, unsigned int cap)
{
    if (name != 0 && cap != 0) name[0] = 0;
    if (text == 0 || field == 0 || field[0] == 0) return 0;
    const char* p = 0;
    const bool wordField = IsWordChar(field[0]);
    for (const char* t = text; *t != 0 && p == 0; ++t)
    {
        if (wordField && t != text && IsWordChar(t[-1])) continue;
        const char* a = t;
        const char* b = field;
        while (*b != 0 && *a == *b) { ++a; ++b; }
        if (*b == 0) p = a;
    }
    if (p == 0) return 0;
    const bool quoted = *p == '\'';
    if (quoted) ++p;
    unsigned long long h = 1469598103934665603ull;
    unsigned int n = 0;
    for (; p[n] != 0; ++n)
    {
        const char ch = p[n];
        if (quoted ? ch == '\'' : (ch == ' ' || ch == '\'' || ch == '"' || ch == ',' || ch == '(' || ch == ')' || ch == ';' || ch == ':')) break;
        h ^= (unsigned char)ch; h *= 1099511628211ull;
        if (name != 0 && n + 1 < cap) { name[n] = ch; name[n + 1] = 0; }
    }
    if (n == 0) return 0;
    return h == 0 ? 1 : h;
}

/* From *cursor (start at 0): the next key with lines held back - its key, how many and the span since the first of them - and
   its count started again; false when no key is left. *from (when given): its slot, for the key's words. */
inline bool TakeHeld(Gate* g, int* cursor, unsigned int nowMs, unsigned long long* key, unsigned int* held, unsigned int* spanMs,
                     const Slot** from = 0)
{
    while (*cursor <= (int)kMaxKeys)
    {
        Slot* s = *cursor < (int)kMaxKeys ? &g->slots[*cursor] : &g->overflow;   /* the overflow slot last */
        ++*cursor;
        if (!s->used || s->held == 0) continue;
        *key = s->key; *held = s->held; *spanMs = nowMs - s->since;
        if (from != 0) *from = s;
        s->held = 0; s->since = nowMs;
        return true;
    }
    return false;
}

enum { kDriftHoldChecks = 2 };   /* far checks in a row before a copy's distance counts as a disagreement */

/* *farChecks: this copy's far checks in a row so far (0 for a new copy); updated here. */
inline bool DriftDisagrees(float driftXZ, float correctDist, int deadHere, int ownerSaysDead, int* farChecks)
{
    if (driftXZ > correctDist) { if (*farChecks < (int)kDriftHoldChecks) ++*farChecks; }
    else *farChecks = 0;
    if (*farChecks >= (int)kDriftHoldChecks) return true;
    return (deadHere != 0) != (ownerSaysDead != 0);
}

/* The drift summary's period in the release build: one line per this long with the characters checked, how many disagreed
   and the worst distance. */
const unsigned int kDriftSummaryMs = 300000u;

/* T-910: the release build's "the first n lines, then none" (coop_log.h SW_FIRSTLOG / SW_FIRSTN), for a line whose count is on a
   REPORT line already: true while *shown is under n, counting this line. */
inline bool FirstLines(unsigned int* shown, unsigned int n)
{
    if (*shown >= n) return false;
    ++*shown;
    return true;
}

/* T-1546 g: a per-subject change check - a subject's line goes on to its gate only when its text differs from the last text that
   subject sent on (never a whole-run "seen" set: a text that comes back after another one goes on again). *last maps subject ->
   its last text; true = changed (and remembered). */
/* T-1546 g fold: the [PUPPET] drift max rose step - a copy's largest drift (game distance units) in power-of-two buckets from 0.25:
   0 under 0.25 (or unreadable), 1 for 0.25 up to 0.5, 2 for 0.5 up to 1, 3 for 1 up to 2, ... (at most 30). A line is written
   only when the copy's largest drift reaches a higher step than any line since its record was made - not on every frame's rise. */
inline int DriftStep(float d)
{
    if (!(d >= 0.25f)) return 0;
    int s = 1;
    float edge = 0.5f;
    while (d >= edge && s < 30) { edge *= 2.0f; ++s; }
    return s;
}

template <class Map, class Key, class Text>
inline bool TextChanged(Map* last, const Key& subject, const Text& text)
{
    typename Map::iterator it = last->find(subject);
    if (it != last->end() && it->second == text) return false;
    (*last)[subject] = text;
    return true;
}

}   /* namespace swlogbudget */
#endif
