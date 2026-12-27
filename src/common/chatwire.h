/* src/common/chatwire.h - IN-GAME TEXT CHAT, as version A of build/pages/chatwindow/index.html shows it. The pure half: the chat message's bytes, the words every line says, the colours, the
 * TO choice's Tab order and search, the kept lines, the fade, which road a message takes, which sound a received message plays
 * (T-815), the chat's first place and layout, when its bar shows, how dark its strips are, and chat.cfg's text.
 * src/coop-plugin/chat.cpp draws the window and feeds these.
 *
 * THE MESSAGE (inner type cooplive::kInnerChat, through the world server's relay; the server stamps the sender's slot, so the
 * sender's name is never read out of the message):
 *     u8 version (1) | u8 kind (0 everyone, 1 faction, 2 private) | u16 target, little-endian (the receiving player's slot for
 *     a private line, 0xFFFF for everyone and faction) | u16 n, little-endian | n bytes of UTF-8 text
 * with 1 <= n <= kMaxBytes, well-formed UTF-8 (no overlong form, no surrogate, nothing past U+10FFFF) and no NUL or other
 * control byte in the text. Anything else is refused whole.
 *
 * Pure: no global, no OS call. C++03 (VS2010 v100).
 */
#ifndef COOP_COMMON_CHATWIRE_H
#define COOP_COMMON_CHATWIRE_H

#include <cstddef>
#include <string>
#include <vector>

namespace chatwire {

enum Kind { kEveryone = 0, kFaction = 1, kPrivate = 2 };
enum Dir { kIn = 0, kOut = 1 };                       /* a private line: received ("From Bob") or sent ("To Bob") */
enum LineKind { kLineTalk = 0, kLineJoin = 1, kLineLeave = 2, kLineGone = 3, kLineNotConnected = 4, kLineMoney = 5, kLinePing = 6 };   /* kLinePing (T-1393): "<name> pinged a spot." - the normal chat text colour, as the approved ping page shows it */   /* kLineMoney (T-810): "You sent Bob c.500" / "Bob sent you c.500" - grey, as the join lines */
/* the TO choice: everyone, my faction, or a player's slot (0 and up) */
const int kToEveryone = -1;
const int kToFaction = -2;

const unsigned char kVersion = 1;
const size_t kMaxChars = 200;        /* the text line takes up to 200 characters (mock-up screen 2) */
const size_t kMaxBytes = 800;        /* 200 characters of at most 4 UTF-8 bytes each */
const size_t kHeader = 6;
const unsigned kNoTarget = 0xFFFF;   /* the target of an everyone or faction line */
const size_t kKeepLines = 100;       /* the window keeps the last 100 lines */
const long kFadeMs = 10000;          /* a line shows 10 seconds in the closed feed ... */
const long kFadeOutMs = 1000;        /* ... then fades out over one more second */

/* ---- the words (mock-up, every one approved) ---- */
inline const char* WindowTitle()   { return "CHAT"; }
inline const char* EveryoneWord()  { return "EVERYONE"; }
inline const char* FactionWord()   { return "MY FACTION"; }
inline const char* OpacityWord()   { return "OPACITY"; }
inline const char* TypeHint()      { return "type a message or /help..."; }
inline const char* SearchHint()    { return "search players..."; }
inline const char* MessageWord()   { return "MESSAGE"; }
inline const char* SeparatorWord() { return "----------"; }
/* the bar's OPTIONS button and the CHAT OPTIONS window it opens */
inline const char* OptionsWord()   { return "OPTIONS"; }
inline const char* OptionsTitle()  { return "CHAT OPTIONS"; }
inline const char* CloseWord()     { return "CLOSE"; }
/* the label left of each tick box, by message kind (Kind) */
inline const char* SoundLabel(int kind)
{
    if (kind == kFaction) return "Sound for MY FACTION messages";
    if (kind == kPrivate) return "Sound for private messages";
    return "Sound for EVERYONE messages";
}

inline std::string JoinLine(const std::string& name)  { return name + " joined the world."; }
inline std::string LeaveLine(const std::string& name) { return name + " left the world."; }
inline std::string GoneLine(const std::string& name)  { return name + " isn't in the world any more."; }
inline std::string NotConnectedLine()                 { return "Not connected - your message wasn't sent."; }

/* A talk line in three parts - the words before the name, the name (its own clickable label), and the rest - so the window can
   make the name a label of its own. LineText is the three joined. */
inline void LineParts(int kind, int dir, const std::string& name, const std::string& text,
                      std::string* pre, std::string* nm, std::string* post)
{
    *nm = name;
    pre->clear();
    if (kind == kFaction) *post = " (faction): " + text;
    else if (kind == kPrivate) { *pre = dir == kOut ? "To " : "From "; *post = ": " + text; }
    else *post = ": " + text;
}
inline std::string LineText(int kind, int dir, const std::string& name, const std::string& text)
{
    std::string a, b, c;
    LineParts(kind, dir, name, text, &a, &b, &c);
    return a + b + c;
}

/* ---- the colours: everyone white, faction green, private pink, join / leave and errors grey; the player's name in a talk line
   gold ---- */
struct Rgb { float r, g, b; };
inline Rgb MakeRgb(float r, float g, float b) { Rgb c; c.r = r; c.g = g; c.b = b; return c; }
enum Colour { kWhite = 0, kGreen = 1, kPink = 2, kGrey = 3, kGold = 4 };
inline int LineColour(int lineKind, int kind)
{
    if (lineKind == kLinePing) return kWhite;   /* T-1393 review fold 10: a ping's line is in the normal chat text colour (the approved page) */
    if (lineKind != kLineTalk) return kGrey;
    if (kind == kFaction) return kGreen;
    if (kind == kPrivate) return kPink;
    return kWhite;
}
/* the player's name in a line: gold in a talk line, whatever its kind; in every other line the line's own colour */
inline int NameColour(int lineKind, int kind) { return lineKind == kLineTalk ? kGold : LineColour(lineKind, kind); }
/* the message kind a TO choice sends, and the colour that message will have: the who-to word and the typed text are in it */
inline int KindOfTo(int to) { return to == kToEveryone ? kEveryone : (to == kToFaction ? kFaction : kPrivate); }
inline int ToColour(int to) { return LineColour(kLineTalk, KindOfTo(to)); }
inline Rgb ColourRgb(int colour)
{
    switch (colour)
    {
    case kGreen: return MakeRgb(0.56f, 0.86f, 0.46f);
    case kPink:  return MakeRgb(0.96f, 0.62f, 0.82f);
    case kGrey:  return MakeRgb(0.66f, 0.66f, 0.66f);
    case kGold:  return MakeRgb(233.0f / 255.0f, 196.0f / 255.0f, 92.0f / 255.0f);
    default:     return MakeRgb(1.0f, 1.0f, 1.0f);
    }
}

/* a colour as 0xRRGGBB */
inline unsigned ColourHex(int colour)
{
    const Rgb c = ColourRgb(colour);
    return ((unsigned)(c.r * 255.0f + 0.5f) << 16) | ((unsigned)(c.g * 255.0f + 0.5f) << 8) | (unsigned)(c.b * 255.0f + 0.5f);
}
/* the typing line's caption after its colour changed from `from` to `to`: every item link in it ends with a code back to the
   line's colour (chatlink::Tagged), and those codes - "#rrggbb" straight after a ']' - are given the new colour. A doubled '#' is a
   typed one and is left alone, as is every other code (a link's own colour). */
inline std::string Recolour(const std::string& caption, unsigned from, unsigned to)
{
    static const char* const hex = "0123456789abcdef";
    std::string a, b, out;
    for (int sh = 20; sh >= 0; sh -= 4) { a += hex[(from >> sh) & 15]; b += hex[(to >> sh) & 15]; }
    for (size_t i = 0; i < caption.size(); )
    {
        if (caption[i] != '#') { out += caption[i++]; continue; }
        if (i + 1 < caption.size() && caption[i + 1] == '#') { out += "##"; i += 2; continue; }
        bool same = i + 6 < caption.size() && i > 0 && caption[i - 1] == ']';
        for (size_t k = 0; same && k < 6; ++k)
        {
            const char c = caption[i + 1 + k];
            same = ((c >= 'A' && c <= 'F') ? (char)(c - 'A' + 'a') : c) == a[k];
        }
        if (!same) { out += caption[i++]; continue; }
        out += "#" + b;
        i += 7;
    }
    return out;
}

/* ---- UTF-8 ---- */
inline bool IsCont(unsigned char c) { return (c & 0xC0) == 0x80; }
inline size_t Utf8Chars(const std::string& s)
{
    size_t n = 0;
    for (size_t i = 0; i < s.size(); ++i) if (!IsCont((unsigned char)s[i])) ++n;
    return n;
}
inline bool IsControl(unsigned char c) { return c < 0x20 || c == 0x7F; }
/* the length of the well-formed UTF-8 character starting at b[i] (1 to 4), 0 = none starts there: a continuation byte, a lead
   byte no character has (C0, C1, F5..FF), a missing continuation byte, an overlong form, a surrogate (U+D800..U+DFFF) or a
   character past U+10FFFF */
const unsigned int kMaxCodePoint = 1114111u;   /* U+10FFFF, the highest Unicode code point */
inline size_t Utf8SeqLen(const unsigned char* b, size_t n, size_t i)
{
    const unsigned char c = b[i];
    if (c < 0x80) return 1;
    size_t len = 0;
    unsigned long cp = 0;
    if (c >= 0xC2 && c <= 0xDF) { len = 2; cp = c & 0x1F; }
    else if (c >= 0xE0 && c <= 0xEF) { len = 3; cp = c & 0x0F; }
    else if (c >= 0xF0 && c <= 0xF4) { len = 4; cp = c & 0x07; }
    else return 0;
    if (n - i < len) return 0;
    for (size_t k = 1; k < len; ++k)
    {
        if (!IsCont(b[i + k])) return 0;
        cp = (cp << 6) | (unsigned long)(b[i + k] & 0x3F);
    }
    if (len == 3 && (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))) return 0;
    if (len == 4 && (cp < 0x10000 || cp > kMaxCodePoint)) return 0;
    return len;
}
/* every byte is part of a well-formed UTF-8 character */
inline bool Utf8Valid(const char* p, size_t n)
{
    const unsigned char* b = (const unsigned char*)p;
    for (size_t i = 0; i < n; )
    {
        const size_t len = Utf8SeqLen(b, n, i);
        if (len == 0) return false;
        i += len;
    }
    return true;
}

/* What the player typed, made ready to send: control characters and every byte that is not part of a well-formed UTF-8
   character dropped, spaces trimmed from both ends, cut to kMaxChars characters (never in the middle of a character).
   "" = nothing to send. */
inline std::string CleanTyped(const std::string& typed)
{
    std::string s;
    s.reserve(typed.size());
    const unsigned char* t = (const unsigned char*)typed.data();
    for (size_t i = 0; i < typed.size(); )
    {
        const size_t len = Utf8SeqLen(t, typed.size(), i);
        if (len == 0) { ++i; continue; }
        if (!(len == 1 && IsControl(t[i]))) s.append(typed, i, len);
        i += len;
    }
    size_t a = 0, b = s.size();
    while (a < b && s[a] == ' ') ++a;
    while (b > a && s[b - 1] == ' ') --b;
    s = s.substr(a, b - a);
    size_t chars = 0, i = 0;
    for (; i < s.size(); ++i)
    {
        if (IsCont((unsigned char)s[i])) continue;
        if (chars == kMaxChars) break;
        ++chars;
    }
    s.erase(i);
    while (!s.empty() && s[s.size() - 1] == ' ') s.erase(s.size() - 1);
    return s;
}

/* ---- the bytes ---- */
/* kind, target (the receiving player's slot, 0..0xFFFE, for a private line; an everyone or faction line carries kNoTarget
   whatever is passed) and the text */
inline bool Encode(int kind, int target, const std::string& text, std::vector<char>* out)
{
    out->clear();
    if (kind < kEveryone || kind > kPrivate || text.empty() || text.size() > kMaxBytes) return false;
    if (kind == kPrivate && (target < 0 || target >= (int)kNoTarget)) return false;
    for (size_t i = 0; i < text.size(); ++i) if (IsControl((unsigned char)text[i])) return false;
    if (!Utf8Valid(text.data(), text.size())) return false;
    const unsigned to = kind == kPrivate ? (unsigned)target : kNoTarget;
    out->push_back((char)kVersion);
    out->push_back((char)(unsigned char)kind);
    out->push_back((char)(unsigned char)(to & 0xFF));
    out->push_back((char)(unsigned char)((to >> 8) & 0xFF));
    out->push_back((char)(unsigned char)(text.size() & 0xFF));
    out->push_back((char)(unsigned char)((text.size() >> 8) & 0xFF));
    out->insert(out->end(), text.begin(), text.end());
    return true;
}
/* *target = the slot a private line names, -1 for an everyone or faction line */
inline bool Decode(const void* p, size_t len, int* kind, int* target, std::string* text)
{
    text->clear();
    const unsigned char* b = (const unsigned char*)p;
    if (b == 0 || len < kHeader + 1) return false;
    if (b[0] != kVersion || b[1] > (unsigned char)kPrivate) return false;
    const unsigned to = (unsigned)b[2] | ((unsigned)b[3] << 8);
    if ((b[1] == (unsigned char)kPrivate) != (to != kNoTarget)) return false;   /* a private line names its player; the others name none */
    const size_t n = (size_t)b[4] | ((size_t)b[5] << 8);
    if (n == 0 || n > kMaxBytes || len != kHeader + n) return false;
    for (size_t i = 0; i < n; ++i) if (IsControl(b[kHeader + i])) return false;
    if (!Utf8Valid((const char*)b + kHeader, n)) return false;
    *kind = (int)b[1];
    *target = b[1] == (unsigned char)kPrivate ? (int)to : -1;
    text->assign((const char*)b + kHeader, n);
    return true;
}

/* ---- what a received line may do ---- */
enum InVerdict { kInTake = 0, kInNotMate = 1, kInNotMine = 2 };
/* the kind is the sender's word: a faction line is kept only from a member of this player's faction, a private line only when
   it names this game's slot */
inline int AcceptIn(int kind, int target, int mySlot, bool senderIsMate)
{
    if (kind == kFaction) return senderIsMate ? kInTake : kInNotMate;
    if (kind == kPrivate) return (mySlot >= 0 && target == mySlot) ? kInTake : kInNotMine;
    return kInTake;
}
/* at most kInPerSecond lines in any one-second window from one sender: true = this line is kept */
const int kInPerSecond = 5;
struct InRate { long long winMs; int n; InRate() : winMs(0), n(0) {} };
inline bool RateTake(InRate* r, long long now)
{
    if (r->n == 0 || now < r->winMs || now - r->winMs >= 1000) { r->winMs = now; r->n = 0; }
    if (r->n >= kInPerSecond) return false;
    ++r->n;
    return true;
}

/* ---- picking who to write to ---- */
/* Tab while typing: EVERYONE -> MY FACTION -> the last player messaged (when there is one) -> EVERYONE */
inline int TabNext(int cur, int lastSlot)
{
    if (cur == kToEveryone) return kToFaction;
    if (cur == kToFaction) return lastSlot >= 0 ? lastSlot : kToEveryone;
    return kToEveryone;
}
inline char LowerAscii(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }
/* the TO list's search line: a case-insensitive part of the name (an empty search matches every name) */
inline bool SearchMatch(const std::string& name, const std::string& search)
{
    if (search.empty()) return true;
    if (search.size() > name.size()) return false;
    for (size_t i = 0; i + search.size() <= name.size(); ++i)
    {
        size_t k = 0;
        while (k < search.size() && LowerAscii(name[i + k]) == LowerAscii(search[k])) ++k;
        if (k == search.size()) return true;
    }
    return false;
}

/* ---- the kept lines ---- */
struct Entry
{
    int lineKind;     /* LineKind */
    int kind;         /* Kind (talk lines) */
    int dir;          /* Dir (private lines) */
    int slot;         /* the player the line names (-1 none); its name is clickable when it is another player */
    std::string name; /* the name as shown */
    std::string text; /* talk: the message; other lines: the whole sentence */
    long long ms;     /* when it arrived (the process's millisecond clock) */
    long long seq;    /* 1, 2, 3 ... in arrival order */
    Entry() : lineKind(kLineTalk), kind(kEveryone), dir(kIn), slot(-1), ms(0), seq(0) {}
};
/* the last kKeepLines lines, oldest first */
struct Ring
{
    std::vector<Entry> lines;
    long long nextSeq;
    Ring() : nextSeq(1) {}
    void Push(const Entry& e)
    {
        Entry c = e;
        c.seq = nextSeq++;
        lines.push_back(c);
        while (lines.size() > kKeepLines) lines.erase(lines.begin());
    }
    void Clear() { lines.clear(); }
};
/* the whole line as one sentence (talk lines through LineText) */
inline std::string EntryText(const Entry& e)
{
    if (e.lineKind == kLineTalk) return LineText(e.kind, e.dir, e.name, e.text);
    return e.text;
}

/* a closed feed's line: fully shown for kFadeMs, then fading to nothing over kFadeOutMs */
inline float FadeAlpha(long long ageMs)
{
    if (ageMs < 0) return 1.0f;
    if (ageMs <= kFadeMs) return 1.0f;
    if (ageMs >= kFadeMs + kFadeOutMs) return 0.0f;
    return 1.0f - (float)(ageMs - kFadeMs) / (float)kFadeOutMs;
}

/* ---- which road a message takes ---- */
enum Plan { kPlanSend = 0, kPlanSelfOnly = 1, kPlanGone = 2, kPlanNotConnected = 3 };
struct Route { int route; int target; };   /* cooplive::kRouteWorld (1) target 0, or kRouteSlot (2) target = slot */
const int kRouteWorldNo = 1, kRouteSlotNo = 2;  /* liveenvelope.h's kRouteWorld / kRouteSlot, as this header does not include it */
/* kind and target from the TO choice; mates = how many other members this player's faction has on this game's table (in the
   world or not); matesIn = those of them in the world now; targetInWorld = the chosen player is in the world now; listKnown =
   this game has the world's player list on its current link (it has none for a moment after the link comes back);
   liveReady = this game's link to the world server is up. Every message needs the link; a faction or private one also needs
   the list (for a faction message that includes this game's faction table, which is forgotten while the link is down) -
   without them it is "not connected", never "gone". A faction with no other member on a known table only shows in this
   player's own chat. */
inline int SendPlan(int kind, int target, int mates, const std::vector<int>& matesIn, bool targetInWorld, bool listKnown,
                    bool liveReady, std::vector<Route>* out)
{
    out->clear();
    if (!liveReady) return kPlanNotConnected;
    if (kind == kFaction)
    {
        if (!listKnown) return kPlanNotConnected;
        if (mates <= 0 || matesIn.empty()) return kPlanSelfOnly;
        for (size_t i = 0; i < matesIn.size(); ++i) { Route r; r.route = kRouteSlotNo; r.target = matesIn[i]; out->push_back(r); }
        return kPlanSend;
    }
    if (kind == kPrivate)
    {
        if (!listKnown) return kPlanNotConnected;
        if (target < 0 || !targetInWorld) return kPlanGone;
        Route r; r.route = kRouteSlotNo; r.target = target; out->push_back(r);
        return kPlanSend;
    }
    Route r; r.route = kRouteWorldNo; r.target = 0; out->push_back(r);
    return kPlanSend;
}

/* ---- the message sounds (T-815, owner 865 / 871) ----
   A received message plays a sound by its kind, each kind with its own switch (all on at first), and none while the chat window
   is open; there is no rate limit. Every kind plays Prospect_Click (owner 2026-10-17: General_Click was too hard to hear) - an
   event of its own in the game's SFX_General_Bank.bnk, posted the way the game posts its own interface clicks. */
const int kSoundKinds = 3;                     /* kEveryone, kFaction, kPrivate */
struct Sounds { int on[kSoundKinds]; Sounds() { on[0] = 1; on[1] = 1; on[2] = 1; } };
/* the sound event a kind plays, 0 for a kind that has none */
inline const char* SoundEventOf(int kind)
{
    if (kind == kEveryone || kind == kFaction || kind == kPrivate) return "Prospect_Click";
    return 0;
}
/* the event to play for a received message of `kind`, or 0: none while the window is open or that kind's switch is off */
inline const char* SoundToPlay(const Sounds& s, int kind, bool windowOpen)
{
    if (windowOpen || kind < 0 || kind >= kSoundKinds || s.on[kind] == 0) return 0;
    return SoundEventOf(kind);
}
/* chat.cfg's key for a kind's switch */
inline const char* SoundKey(int kind)
{
    if (kind == kFaction) return "sound_faction";
    if (kind == kPrivate) return "sound_direct";
    return "sound_everyone";
}

/* ---- chat.cfg: the chat's place, size and opacity, and the three sound switches ----
   chosen: 1 = the player put the chat there (dragged or resized it), 0 = the first place, which follows Kenshi's character panel,
   -1 = the file does not say (written before the key was). */
struct Cfg { int x, y, w, h, opacity, chosen; Cfg() : x(0), y(0), w(0), h(0), opacity(60), chosen(-1) {} };
/* the least width holds the typing line's empty-line words beside the who-to button */
const int kMinW = 400, kMinH = 180;
const int kDefaultOpacity = 60;
inline std::string IntText(int v)
{
    char b[16]; int i = 15; b[i] = 0;
    const bool neg = v < 0;
    unsigned u = neg ? (unsigned)(-(long long)v) : (unsigned)v;
    do { b[--i] = (char)('0' + u % 10); u /= 10; } while (u != 0 && i > 1);
    if (neg) b[--i] = '-';
    return std::string(b + i);
}
inline std::string CfgFormat(const Cfg& c)
{
    return "x=" + IntText(c.x) + "\r\ny=" + IntText(c.y) + "\r\nw=" + IntText(c.w) + "\r\nh=" + IntText(c.h)
         + "\r\nopacity=" + IntText(c.opacity) + (c.chosen >= 0 ? "\r\nchosen=" + IntText(c.chosen != 0 ? 1 : 0) : std::string()) + "\r\n";
}
inline bool ParseInt(const std::string& s, int* v)
{
    if (s.empty() || s.size() > 7) return false;
    size_t i = 0; bool neg = false;
    if (s[0] == '-') { neg = true; i = 1; if (s.size() == 1) return false; }
    int n = 0;
    for (; i < s.size(); ++i) { if (s[i] < '0' || s[i] > '9') return false; n = n * 10 + (s[i] - '0'); }
    *v = neg ? -n : n;
    return true;
}
/* the window keys and the sound switches, one file */
inline std::string CfgFormat(const Cfg& c, const Sounds& snd)
{
    std::string t = CfgFormat(c);
    for (int k = 0; k < kSoundKinds; ++k) t += std::string(SoundKey(k)) + "=" + (snd.on[k] != 0 ? "1" : "0") + "\r\n";
    return t;
}
/* the sound switches, read on their own: whatever else the file holds or lacks (a damaged or missing window key throws the
   window's place away, never the switches), each switch is its key's 0 or 1, else on */
inline void SoundsParse(const std::string& text, Sounds* out)
{
    Sounds s;
    size_t at = 0;
    while (at < text.size())
    {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == ' ')) line.erase(line.size() - 1);
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq), v = line.substr(eq + 1);
        if (v != "0" && v != "1") continue;
        for (int i = 0; i < kSoundKinds; ++i) if (k == SoundKey(i)) s.on[i] = v == "1" ? 1 : 0;
    }
    *out = s;
}
/* true = x, y, w and h were all read (opacity is optional, 0..100, else the default; chosen is optional, 0 or 1, else -1) */
inline bool CfgParse(const std::string& text, Cfg* out)
{
    Cfg c;
    int have = 0;
    size_t at = 0;
    while (at < text.size())
    {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        while (!line.empty() && (line[line.size() - 1] == '\r' || line[line.size() - 1] == ' ')) line.erase(line.size() - 1);
        const size_t eq = line.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = line.substr(0, eq);
        int v = 0;
        if (!ParseInt(line.substr(eq + 1), &v)) continue;
        if (k == "x") { c.x = v; have |= 1; }
        else if (k == "y") { c.y = v; have |= 2; }
        else if (k == "w") { c.w = v; have |= 4; }
        else if (k == "h") { c.h = v; have |= 8; }
        else if (k == "opacity" && v >= 0 && v <= 100) c.opacity = v;
        else if (k == "chosen" && (v == 0 || v == 1)) c.chosen = v;
    }
    if (have != 15) return false;
    *out = c;
    return true;
}
/* The window on screen at any resolution: no smaller than kMinW x kMinH, no larger than the screen, wholly inside it. */
inline Cfg FitRect(const Cfg& in, int vw, int vh)
{
    Cfg c = in;
    if (vw < kMinW) vw = kMinW;
    if (vh < kMinH) vh = kMinH;
    if (c.w < kMinW) c.w = kMinW;
    if (c.h < kMinH) c.h = kMinH;
    if (c.w > vw) c.w = vw;
    if (c.h > vh) c.h = vh;
    if (c.x > vw - c.w) c.x = vw - c.w;
    if (c.y > vh - c.h) c.y = vh - c.h;
    if (c.x < 0) c.x = 0;
    if (c.y < 0) c.y = 0;
    if (c.opacity < 0) c.opacity = 0;
    if (c.opacity > 100) c.opacity = 100;
    return c;
}
/* the first place the chat had while it was a box over the character panel. A file without `chosen` that holds exactly this place
   (on the screen it is read on) was never placed by the player. */
inline Cfg OldFirstRect(int vw, int vh)
{
    Cfg c;
    c.w = vw * 30 / 100; if (c.w < 360) c.w = 360; if (c.w > 640) c.w = 640;
    c.h = vh * 30 / 100; if (c.h < 220) c.h = 220; if (c.h > 420) c.h = 420;
    c.x = 10;
    c.y = vh - c.h - vh * 22 / 100;
    c.opacity = kDefaultOpacity;
    return FitRect(c, vw, vh);
}
/* did the player choose the place in `c`, as chat.cfg gave it? */
inline bool PlaceChosen(const Cfg& c, int vw, int vh)
{
    if (c.chosen >= 0) return c.chosen != 0;
    const Cfg o = OldFirstRect(vw, vh);
    return c.x != o.x || c.y != o.y || c.w != o.w || c.h != o.h;
}
/* The first place: the left side, its bottom just above Kenshi's character panel, whose top edge is at panelTop (chat.cpp PanelTop
   reads it off the screen). PanelTopGuess is used while it cannot be read: the highest the panel's top gets in Kenshi's own layout
   (Kenshi_MainPanel.layout: the bounty plate of the unfolded panel, 0.5306 of the screen's height), so the chat is never over it. */
const int kFirstGap = 2;
inline int PanelTopGuess(int vh) { return vh * 53 / 100; }
inline Cfg FirstRect(int vw, int vh, int panelTop)
{
    Cfg c;
    c.w = vw * 30 / 100; if (c.w > 640) c.w = 640;
    c.h = vh * 24 / 100; if (c.h > 360) c.h = 360;
    if (c.w < kMinW) c.w = kMinW;
    if (c.h < kMinH) c.h = kMinH;
    c.x = 10;
    c.y = panelTop - kFirstGap - c.h;
    c.opacity = kDefaultOpacity;
    c.chosen = 0;
    return FitRect(c, vw, vh);
}

/* ---- how dark: OPACITY (0..100) sets the strip behind each message row and the even ground behind them all. At 0 a strip is
   still dark enough to read on (it never goes) and the ground is still drawn; at the first opacity (60) they are the approved
   picture's; in between and above, straight lines. ---- */
inline float OpacityMix(int opacity, float at0, float at60, float at100)
{
    if (opacity <= 0) return at0;
    if (opacity >= 100) return at100;
    if (opacity <= 60) return at0 + (at60 - at0) * (float)opacity / 60.0f;
    return at60 + (at100 - at60) * (float)(opacity - 60) / 40.0f;
}
inline float StripAlpha(int opacity)  { return OpacityMix(opacity, 0.30f, 0.50f, 0.90f); }
inline float GroundAlpha(int opacity) { return OpacityMix(opacity, 0.08f, 0.35f, 0.80f); }
const float kBarAlpha = 0.92f;   /* the bar is the same at every opacity */

/* ---- when the bar and the ground show ----
   open: the chat is open (closed it has neither); lever: a test asked for them; drag: the chat is being dragged or resized; list:
   the who-to list is open; options: CHAT OPTIONS is open; modal: a window that takes every click is up; inside: the mouse is in the
   chat's rectangle (the bar's room and the typing row included); button: a mouse button is down; was: they showed at the last look.
   A mouse button held while they did not show belongs to the game (a selection box, a camera turn): passing over the chat
   with it brings nothing up. The chat takes the mouse over its messages exactly while this is true. */
struct BarFacts { bool open, lever, drag, list, options, modal, inside, button, was; BarFacts() : open(false), lever(false), drag(false), list(false), options(false), modal(false), inside(false), button(false), was(false) {} };
inline bool BarShows(const BarFacts& f)
{
    if (!f.open) return false;
    if (f.lever || f.drag || f.list || f.options) return true;
    return !f.modal && f.inside && (f.was || !f.button);
}
inline bool RectHas(const Cfg& c, int x, int y) { return x >= c.x && y >= c.y && x < c.x + c.w && y < c.y + c.h; }

/* ---- the layout: every control's place in the chat's rectangle, from its size and the measured widths of its words ----
   The top kBarH are the bar's room, kept empty while the bar does not show: CHAT, OPTIONS, X. Then the messages, on the ground while the
   bar shows. Then one row: the who-to button and the typing line to the right edge. The resize grip lies on the typing line's
   bottom-right corner, past the end of its text. */
const int kBarH = 26, kRowH = 28, kRowGap = 4;
const int kGripSize = 12;
const int kScrollW = 20;   /* the messages' scroll bar (Kenshi_ScrollViewEmpty): its room is kept free whether it shows or not */
struct WinBox { int x, y, w, h; };
inline void SetWinBox(WinBox* b, int x, int y, int w, int h) { b->x = x; b->y = y; b->w = w; b->h = h; }
struct WinLayout { WinBox bar, title, opt, close, ground, view, toBtn, edit, hint, grip; };
/* titleW, optWordW, toCapW: the measured widths of CHAT, OPTIONS and the who-to button's caption, in the message font; a button's own
   font is about a seventh wider.
   The layout is written through out, not returned by value: VS2010's x64 optimiser stores a returned struct of 16 bytes or more
   with aligned SSE moves (movaps), taking the caller's return slot to be 16-byte aligned while the caller may place it at an
   8-byte boundary, and the store then faults. A plain pointer carries no such assumption, so every box is stored field by field. */
inline void WindowLayout(int W, int H, int titleW, int optWordW, int toCapW, WinLayout* out)
{
    WinLayout& L = *out;
    SetWinBox(&L.bar, 0, 0, W, kBarH);
    SetWinBox(&L.close, W - 4 - 24, 1, 24, 24);
    int optW = optWordW * 115 / 100 + 16;
    if (optW < 64) optW = 64;
    SetWinBox(&L.opt, L.close.x - 10 - optW, 1, optW, 24);
    SetWinBox(&L.title, 10, 0, titleW + 12, kBarH);
    const int row = H - kRowH;
    int toW = toCapW * 115 / 100 + 24;
    const int toMost = W * 40 / 100;   /* a long name is cut: the typing line keeps more than half the row */
    if (toW > toMost) toW = toMost;
    if (toW < 80) toW = 80;
    SetWinBox(&L.toBtn, 0, row, toW, kRowH);
    SetWinBox(&L.edit, toW + 4, row, W - toW - 4, kRowH);
    SetWinBox(&L.hint, L.edit.x + 9, row, L.edit.w - 9 - kGripSize, kRowH);
    SetWinBox(&L.grip, W - kGripSize, H - kGripSize, kGripSize, kGripSize);
    SetWinBox(&L.ground, 0, kBarH, W, row - kRowGap - kBarH);
    SetWinBox(&L.view, 2, kBarH + 4, W - 4, row - kRowGap - 2 - (kBarH + 4));
}
inline bool WinBoxesOverlap(const WinBox& a, const WinBox& b) { return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h; }

/* ---- the test lever's fixed sentences (the lever never takes free text: every command is logged) ---- */
const int kSampleCount = 4;
inline const char* Sample(int i)
{
    static const char* const kSample[kSampleCount] = {
        "heading to the Hub, need anything?",
        "bring bread",
        "can you hold the gate?",
        "on my way"
    };
    return (i >= 1 && i <= kSampleCount) ? kSample[i - 1] : "";
}

}   /* namespace chatwire */

#endif
