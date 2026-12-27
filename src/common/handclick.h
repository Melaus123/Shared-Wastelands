/* src/common/handclick.h - TEST-ONLY `handclick`: the pure parts of a click made without a hand (items.cpp HandClickTick runs it).
 *
 * ONE RULE, koturn.h's: nothing in here reads engine memory, reads a global, calls the operating system or includes an engine header, so
 * the offline suite drives it directly.
 *
 * WHAT THE LEVER DOES. A hand's click on an inventory is five things over several frames: the mouse arrives, Shift goes down, the button
 * goes down, the button comes up, Shift comes up. The lever calls the engine's own key and mouse listeners at those moments; only the
 * device layer in front of them is left out. Every frame it puts the mouse where it belongs, so a real mouse moving over the window
 * is seen (the position was changed in between), counted, and makes the click's result an error.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#ifndef SW_HANDCLICK_H
#define SW_HANDCLICK_H

#include <string>
#include <vector>

namespace handclick {

enum { kVerbBad = 0, kVerbClick, kVerbOpen, kVerbSpawn, kVerbList, kVerbClose, kVerbResult };
enum { kToSame = 0, kToPoint, kToGround };

struct Cmd
{
    int verb;
    int item;              /* 1 = aimed at an item of the opened body's window, 0 = at x, y */
    int n;                 /* that item: the n-th (1 = the first), 0 = by word */
    std::string word;      /* its template id, or a part of its name */
    int x, y;
    int button;            /* 0 left, 1 right */
    int shift;
    int to, tx, ty;        /* where the button comes up */
    int person;            /* open: 1 = a person, 0 = an animal */
    int down;              /* open: 1 = knocked out, 0 = dead */
    int fresh;             /* open: 1 = only one this lever has not opened yet */
    std::string tmpl;      /* spawn: the template, its place from the captured character */
    int dx, dz;
    Cmd() : verb(kVerbBad), item(0), n(0), x(0), y(0), button(0), shift(0), to(kToSame), tx(0), ty(0), person(0), down(0), fresh(0), dx(60), dz(0) {}
};

inline const char* Usage()
{
    return "usage: handclick <x> <y> left|right [shift] [to:<x>,<y>|to:ground] | item:<n|template id|part of the name, _ for a space> left|right [shift] [to:...]"
           " | open deadanimal|deadperson|downanimal|downperson [new] | list | close | result | spawn <Template> [dx] [dz]";
}
inline int Num(const std::string& s, int lo, int hi, int* out)
{
    const size_t neg = (!s.empty() && s[0] == '-') ? 1 : 0;
    if (s.size() == neg || s.size() - neg > 6) return 0;
    int v = 0;
    for (size_t i = neg; i < s.size(); ++i) { if (s[i] < '0' || s[i] > '9') return 0; v = v * 10 + (s[i] - '0'); }
    if (neg != 0) v = -v;
    if (v < lo || v > hi) return 0;
    *out = v;
    return 1;
}
const int kMaxPixel = 16383;
/* the command's words. 1 = understood; 0 = not (the caller answers Usage()) */
inline int Parse(const std::string& line, Cmd* out)
{
    std::vector<std::string> t;
    std::string cur;
    for (size_t i = 0; i <= line.size(); ++i)
    {
        if (i == line.size() || line[i] == ' ' || line[i] == '\t' || line[i] == '\r' || line[i] == '\n') { if (!cur.empty()) t.push_back(cur); cur.clear(); }
        else cur += line[i];
    }
    Cmd c;
    if (t.empty()) return 0;
    if (t[0] == "list" || t[0] == "close" || t[0] == "result")
    {
        if (t.size() != 1) return 0;
        c.verb = (t[0] == "list") ? kVerbList : (t[0] == "close" ? kVerbClose : kVerbResult);
        *out = c;
        return 1;
    }
    if (t[0] == "open")
    {
        if (t.size() < 2 || t.size() > 3 || (t[1] != "deadanimal" && t[1] != "deadperson" && t[1] != "downanimal" && t[1] != "downperson") || (t.size() == 3 && t[2] != "new")) return 0;
        c.fresh = (t.size() == 3) ? 1 : 0;
        c.verb = kVerbOpen; c.person = (t[1].substr(4) == "person") ? 1 : 0; c.down = (t[1][1] == 'o') ? 1 : 0;
        *out = c;
        return 1;
    }
    if (t[0] == "spawn")
    {
        size_t end = t.size();
        int a = 0, b = 0;
        if (end >= 4 && Num(t[end - 2], -900, 900, &a) != 0 && Num(t[end - 1], -900, 900, &b) != 0) { c.dx = a; c.dz = b; end -= 2; }
        else if (end >= 3 && Num(t[end - 1], -900, 900, &a) != 0) { c.dx = a; --end; }
        for (size_t i = 1; i < end; ++i) c.tmpl += (i > 1 ? " " : "") + t[i];
        if (c.tmpl.empty()) return 0;
        c.verb = kVerbSpawn;
        *out = c;
        return 1;
    }
    size_t at = 0;
    if (t[0].compare(0, 5, "item:") == 0)
    {
        const std::string w = t[0].substr(5);
        if (w.empty()) return 0;
        c.item = 1;
        if (Num(w, 1, 999, &c.n) == 0)
        {
            c.n = 0; c.word = w;
            int digits = 1;
            for (size_t i = 0; i < w.size(); ++i) if (w[i] < '0' || w[i] > '9') digits = 0;
            if (digits != 0) return 0;   /* item:0, item:1000 */
        }
        at = 1;
    }
    else
    {
        if (t.size() < 2 || Num(t[0], 0, kMaxPixel, &c.x) == 0 || Num(t[1], 0, kMaxPixel, &c.y) == 0) return 0;
        at = 2;
    }
    if (at >= t.size() || (t[at] != "left" && t[at] != "right")) return 0;
    c.button = (t[at] == "right") ? 1 : 0;
    ++at;
    if (at < t.size() && t[at] == "shift") { c.shift = 1; ++at; }
    if (at < t.size() && t[at].compare(0, 3, "to:") == 0)
    {
        const std::string w = t[at].substr(3);
        const size_t comma = w.find(',');
        if (w == "ground") c.to = kToGround;
        else if (comma != std::string::npos && Num(w.substr(0, comma), 0, kMaxPixel, &c.tx) != 0 && Num(w.substr(comma + 1), 0, kMaxPixel, &c.ty) != 0) c.to = kToPoint;
        else return 0;
        ++at;
    }
    if (at != t.size()) return 0;
    c.verb = kVerbClick;
    *out = c;
    return 1;
}

/* THE FRAMES (1 = the first). The mouse stands on the point before anything is pressed; the button is held kHold frames; with a release
   point elsewhere the mouse moves there in the first frames of the hold and rests on it, so the engine's own hover has seen it. */
const int kFrameShiftDown = 5, kFramePress = 8, kHold = 8, kFrameRelease = kFramePress + kHold, kFrameShiftUp = kFrameRelease + 2, kFrameEnd = kFrameShiftUp + 12;
const int kMoveFrames = 4;
enum { kActMove = 0, kActShiftDown, kActPress, kActRelease, kActShiftUp, kActEnd };
inline int ActAt(int frame, int shift)
{
    if (frame == kFrameShiftDown && shift != 0) return kActShiftDown;
    if (frame == kFramePress) return kActPress;
    if (frame == kFrameRelease) return kActRelease;
    if (frame == kFrameShiftUp && shift != 0) return kActShiftUp;
    return frame >= kFrameEnd ? kActEnd : kActMove;
}
inline void PosAt(int frame, int x, int y, int tx, int ty, int* ox, int* oy)
{
    int k = frame - kFramePress;   /* 0 = the press */
    if (k < 0) k = 0;
    if (k > kMoveFrames) k = kMoveFrames;
    *ox = x + (tx - x) * k / kMoveFrames;
    *oy = y + (ty - y) * k / kMoveFrames;
}
/* the middle of a grid square on the screen, by the engine's pickup arithmetic: (mouse - the grid's left) / the square's size */
inline int SquareMiddle(int origin, int cell, int size) { return origin + cell * size + size / 2; }

/* THE ROAD a release takes (Read, 1.0.65 0x715DD0): right = the quick transfer; left with something on the cursor by the two hover
   fields the engine keeps - no window under the mouse, a window but no section that takes the item, a section */
enum { kRoadQuick = 0, kRoadNothingHeld, kRoadWorld, kRoadPutBack, kRoadPlace };
inline int Road(int button, int held, int hoverWindow, int hoverSection)
{
    if (button != 0) return kRoadQuick;
    if (held == 0) return kRoadNothingHeld;
    if (hoverWindow == 0) return kRoadWorld;
    return hoverSection != 0 ? kRoadPlace : kRoadPutBack;
}
inline const char* RoadWord(int r)
{
    return r == kRoadQuick ? "the right button's quick transfer" : r == kRoadNothingHeld ? "nothing on the cursor to put down"
         : r == kRoadWorld ? "released over no window (0x712AD0)" : r == kRoadPlace ? "placed into the section under the mouse"
         : "handed back to its source (0x70D000)";
}

/* WHERE THE ITEM IS afterwards. By its address first; an item merged into a stack is gone as an object, so then the counts of its
   template tell: gained by the looter, or none missing on the body. dBag / dBody: the counts' change over the click */
enum { kNowCursor = 0, kNowBag, kNowBody, kNowBagMerged, kNowBodyMerged, kNowGround, kNowNowhere };
inline int Where(int cursor, int inBag, int inBody, int dBag, int dBody, int lifted, int ground)
{
    if (cursor != 0) return kNowCursor;
    if (inBag != 0) return kNowBag;
    if (inBody != 0) return kNowBody;
    if (dBag > 0) return kNowBagMerged;
    if (lifted != 0 && dBody == 0) return kNowBodyMerged;
    return ground != 0 ? kNowGround : kNowNowhere;
}
inline const char* WhereWord(int w)
{
    return w == kNowCursor ? "CURSOR" : w == kNowBag ? "BAG" : w == kNowBody ? "BODY" : w == kNowBagMerged ? "BAG (merged into a stack)"
         : w == kNowBodyMerged ? "BODY (merged into a stack)" : w == kNowGround ? "GROUND" : "NOWHERE";
}

}   /* namespace handclick */
#endif
