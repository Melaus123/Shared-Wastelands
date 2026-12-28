#pragma once
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "bugreport.h"
/* havoklines.h - THE PART OF KENSHI'S OWN Havok.log THAT GOES INTO A BUG REPORT, pure so the offline suite runs it. Kenshi writes that
   file in its own folder, new at each start; it is the only place that says whether a house's inside was built and joined to the ground
   outside. Kept: its lines about the walking map of one area and the eight round it, newest first when there are too many.

   THE LINES (KindAt). A line names its area by a pair 'x,y', by a piece's number, or by a place. A piece's number is in hex: an outdoor
   one is the area's x + 256 * its y; an indoor one is above 0xFFFF, and its low 16 bits are the area's x + 64 * its y + 1. A line of a
   kind that names no area ('3 sections added') belongs to the line before it that does.

   NO FOLDER NAMES. 'Loading file<path>' lines hold a player's folders, so with them perhaps the Windows name: no line with those words
   is ever kept, and from every kept line everything from the first word that looks like a path on is cut (CutPath). The report's own
   scrubbing (coopbug::ScrubLog) runs over the result like over every log. */

namespace havoklines {

const char* const kFile = "havok-lines.txt";
const size_t kKeepBytes = 65536;             /* the kept lines' bytes, before the zip */
const size_t kLineMax = 200;
const unsigned long long kReadWindow = 8u * 1024u * 1024u;   /* the file's newest bytes are looked through: a day of play */
const float kAreaSide = 4608.0f;

struct Areas { int n; int x[2], y[2]; };     /* the areas a line names: none, one, or the two of a join */
inline void AreaAdd(Areas* a, int x, int y) { if (a->n < 2 && x >= 0 && x < 64 && y >= 0 && y < 64) { a->x[a->n] = x; a->y[a->n] = y; ++a->n; } }
inline void AreaOfId(Areas* a, unsigned int id)
{
    if (id <= 0xFFFFu) { AreaAdd(a, (int)(id & 0xFFu), (int)(id >> 8)); return; }
    const int low = (int)(id & 0xFFFFu) - 1;
    if (low >= 0 && low < 64 * 64) AreaAdd(a, low % 64, low / 64);
}
inline bool Digit(char c) { return c >= '0' && c <= '9'; }
/* a hex number that ends at a blank, a bracket or the end; 0 = none there */
inline int HexAt(const std::string& s, size_t i, unsigned int* v)
{
    size_t k = i;
    unsigned int n = 0;
    for (; k < s.size() && k < i + 9; ++k)
    {
        const char c = s[k];
        const int d = Digit(c) ? c - '0' : (c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1);
        if (d < 0) break;
        n = n * 16u + (unsigned int)d;
    }
    if (k == i || k > i + 8 || (k < s.size() && s[k] != ' ' && s[k] != ']')) return 0;
    *v = n;
    return 1;
}
inline int PairAt(const std::string& s, size_t i, int* x, int* y)
{
    int v[2] = { 0, 0 };
    for (int k = 0; k < 2; ++k)
    {
        const size_t from = i;
        while (i < s.size() && Digit(s[i]) && i < from + 3) { v[k] = v[k] * 10 + (s[i] - '0'); ++i; }
        if (i == from || (k == 0 && (i >= s.size() || s[i++] != ','))) return 0;
    }
    *x = v[0]; *y = v[1];
    return 1;
}
/* three numbers with blanks between them: a place */
inline int PlaceAt(const std::string& s, size_t i, float* p)
{
    return i < s.size() && sscanf(s.c_str() + i, "%f %f %f", &p[0], &p[1], &p[2]) == 3 ? 1 : 0;
}
inline bool Starts(const std::string& s, const char* w) { return s.compare(0, strlen(w), w) == 0; }
inline bool Ends(const std::string& s, const char* w) { const size_t n = strlen(w); return s.size() >= n && s.compare(s.size() - n, n, w) == 0; }

/* kOther = not about the walking map, never kept; kArea = it names its area (*a; a->n 0 = it could not be read); kNear = it names none */
enum { kOther = 0, kArea = 1, kNear = 2 };
/* t: the line without its clock */
inline int KindAt(const std::string& t, Areas* a)
{
    static const char* const pair[] = { "Hash mismatch ", "Starting generation task - zone: ", "Adding sector ", "Unload sector ", "Create zone instance ", "Deferred load zone ",
                                        "Stitching zone ", "Stitching with existing zone ", "Stitching with unloaded zone ", "Stitching with completed task " };
    static const char* const id[] = { "Adding navmesh instance ", "Navmesh " };
    a->n = 0;
    int x = 0, y = 0;
    unsigned int v = 0;
    for (size_t i = 0; i < sizeof pair / sizeof pair[0]; ++i)
        if (Starts(t, pair[i])) { if (PairAt(t, strlen(pair[i]), &x, &y) != 0) AreaAdd(a, x, y); return kArea; }
    if (Starts(t, "Adding interior for ") || Starts(t, "Job added: "))
    {
        const size_t b = t.rfind('[');
        if (b == std::string::npos) return kNear;
        if (HexAt(t, b + 1, &v) != 0) AreaOfId(a, v);
        return kArea;
    }
    if (Starts(t, "Stitch: No connections between "))
    {
        const size_t one = strlen("Stitch: No connections between "), two = t.find(" and ", one);
        if (HexAt(t, one, &v) != 0) AreaOfId(a, v);
        if (two != std::string::npos && HexAt(t, two + 5, &v) != 0) AreaOfId(a, v);
        return kArea;
    }
    if (Starts(t, "Door "))
    {
        size_t at = t.find(" open at ");
        size_t from = at == std::string::npos ? at : at + 9;
        if (at == std::string::npos) { at = t.find(" closed at "); from = at == std::string::npos ? at : at + 11; }
        if (at == std::string::npos) return kOther;
        float p[3];
        if (PlaceAt(t, from, p) != 0 && fabsf(p[0]) < 1.0e6f && fabsf(p[2]) < 1.0e6f) AreaAdd(a, (int)floorf(p[0] / kAreaSide) + 32, (int)floorf(p[2] / kAreaSide) + 32);
        return kArea;
    }
    if (Starts(t, "delete instance "))
    {
        const size_t b = t.find(' ', strlen("delete instance "));
        if (b != std::string::npos && HexAt(t, b + 1, &v) != 0) AreaOfId(a, v);
        return kArea;
    }
    for (size_t i = 0; i < sizeof id / sizeof id[0]; ++i)
        if (Starts(t, id[i]) && (i == 0 || t.find(" stitching took ") != std::string::npos))
        {
            if (HexAt(t, strlen(id[i]), &v) != 0) AreaOfId(a, v);
            return kArea;
        }
    if (Starts(t, "No valid interior navmesh for ") || Starts(t, "Found instance in addList") || (Starts(t, "Skipped ") && Ends(t, " interior meshes"))
        || Ends(t, " sections added") || Ends(t, " building carvers")) return kNear;
    return kOther;
}
/* where the text behind 'hh:mm:ss: ' begins; 0 = no clock */
inline size_t ClockEnd(const std::string& s)
{
    static const char form[] = "00:00:00: ";
    for (size_t i = 0; i < 10; ++i) if (i >= s.size() || (form[i] == '0' ? !Digit(s[i]) : s[i] != form[i])) return 0;
    return 10;
}
/* cuts everything from the first word that holds a slash of either kind on, a drive's or a share's with it; 1 = something was cut. A
   folder's name may hold blanks, so nothing behind it can be told from it */
inline int CutPath(std::string* s)
{
    const size_t at = s->find_first_of("\\/");
    if (at == std::string::npos) return 0;
    size_t from = at;
    while (from > 0 && (*s)[from - 1] != ' ') --from;
    s->resize(from);
    *s += "<path cut>";
    return 1;
}

struct Extract
{
    std::string text;                            /* the kept lines, each ending "\r\n" */
    unsigned long long lines, kept, older, files, paths;   /* the file's lines; kept; the oldest ones the size limit took; file-loading lines left out; kept lines with a path cut out */
    Extract() : lines(0), kept(0), older(0), files(0), paths(0) {}
};
/* the lines of area (x, y) and the eight round it */
inline void Pick(const std::string& raw, int x, int y, size_t keepBytes, Extract* e)
{
    *e = Extract();
    std::vector<std::string> keep;
    int here = 0;                                /* the last line that names an area names one of the nine */
    for (size_t i = 0; i < raw.size(); )
    {
        size_t n = raw.find('\n', i);
        if (n == std::string::npos) n = raw.size();
        std::string l = raw.substr(i, n - i);
        i = n + 1;
        while (!l.empty() && l[l.size() - 1] == '\r') l.resize(l.size() - 1);
        if (l.empty()) continue;
        ++e->lines;
        if (l.find("Loading file") != std::string::npos) { ++e->files; continue; }
        Areas a;
        const int kind = KindAt(l.substr(ClockEnd(l)), &a);
        if (kind == kOther) continue;
        if (kind == kArea)
        {
            here = 0;
            for (int k = 0; k < a.n; ++k) if (a.x[k] >= x - 1 && a.x[k] <= x + 1 && a.y[k] >= y - 1 && a.y[k] <= y + 1) here = 1;
        }
        if (here == 0) continue;
        if (CutPath(&l) != 0) ++e->paths;
        if (l.size() > kLineMax) l.resize(kLineMax);
        for (size_t k = 0; k < l.size(); ++k) if ((unsigned char)l[k] < 32) l[k] = '?';
        keep.push_back(l);
    }
    size_t from = keep.size(), bytes = 0;
    while (from > 0 && bytes + keep[from - 1].size() + 2 <= keepBytes) bytes += keep[--from].size() + 2;
    e->older = from;
    e->kept = keep.size() - from;
    e->text.reserve(bytes);
    for (; from < keep.size(); ++from) { e->text += keep[from]; e->text += "\r\n"; }
}
inline std::string N(unsigned long long v) { return coopbug::NoteNum(v); }
/* the file as it goes into the report: a head that says what was left out, then the lines. clock: this computer's own time now, the
   clock Havok.log and the [HOUSEIN] lines of the mod's log use */
inline std::string FileText(const Extract& e, int x, int y, unsigned long long fileBytes, unsigned long long unseen, const std::string& clock)
{
    std::string s = "The lines of Kenshi's own Havok.log about the walking map of area " + N((unsigned long long)x) + "," + N((unsigned long long)y) + " and the eight areas round it.\r\n";
    s += "Made at " + clock + " by this computer's clock, the one these lines use. Havok.log: " + N(fileBytes) + " bytes, " + N(e.lines) + " lines read";
    if (unseen != 0) s += ", its oldest " + N(unseen) + " bytes not looked at";
    s += ".\r\nKept: " + N(e.kept) + " lines. Cut: " + N(e.older) + " older lines of these areas (size limit), " + N(e.files) + " file-loading lines (they hold folder names), the paths in " + N(e.paths)
         + " kept lines. Lines of other areas and other kinds are not here.\r\n\r\n";
    return s + e.text;
}
/* its place in the size limit: whole or not at all, and gone before any log of this launch, the ones before it or a nearby player's
   loses a byte (the order of a kept crashed launch's files, taken first there) */
inline coopbug::BudgetPart Part(unsigned long long overhead, unsigned long long compressed)
{
    coopbug::BudgetPart p;
    p.fixed = overhead + sizeof(coopbug::kFinalBlock);
    p.segBytes.push_back(compressed);
    p.order = coopbug::kOrderKeptCrash;
    p.cutFirst = 1 << 20;
    return p;
}

}   /* namespace havoklines */
