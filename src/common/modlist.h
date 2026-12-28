/* src/common/modlist.h - settings5 S5 (docs/design-settings1.md section 4; user decision 2026-09-26: every player's
 * mods must match EXACTLY - there is no allow-list): THE MOD LIST ON THE STORE LINK, ITS COMPARISON AND ITS WORDS.
 *
 * The list is the S1 fingerprint's own rows (settings.cpp ComputeFingerprint): the active mods in load order as
 * "name|version|crc", and the plugin DLLs named in the available mods' RE_Kenshi.json, sorted, as "dll|crc" - the
 * co-op mod itself left out (its compatibility is the protocol number). One of Kenshi's own four data files that is changed, or that its
 * game cannot judge, is a row at the start of the active mods (basefiles.h). It travels at the end of the store HELLO
 * (store protocol 46). The notebook keeps the world's copy in the world's folder (mods.txt), and a HELLO whose list
 * differs is refused with kRefuseMods (storelink.h), the world's list riding in the REFUSE - so the refused game can
 * name what differs, in words a player can act on, on its own title screen.
 * T-246 (owner decision 199 b, 2026-09-29): a differing game is WARNED AND LET IN under DIFFERENT MODS Accepted: the world's
 * list rides in the WELCOME (kModsDiffers, store protocol 57) and the game tells its player once in its world (ModWarnText,
 * owner 200, titled MODS DON'T MATCH). T-247 (2026-11-15): the refusal is the world rule DIFFERENT MODS Rejected, the default
 * (ModsHelloDecideWorld below). A world's list is set only by an admin or by hand (T-1634, owner 2177): an admin or the host joining
 * a world with no list, or with one that differs from its own, is asked (THE MODS QUESTION, ModsAskDecide below); a host whose game
 * starts the world's server is asked on HOST GAME, before it is started (ModsTitleAskDecide).
 *
 * Pure: no global, no operating-system call, no engine header. Compiled into the plugin, the notebook and the offline
 * test exe, so the two ends cannot hold two ideas of what "the same mods" means. C++03 (VS2010 v100).
 */
#ifndef COOP_COMMON_MODLIST_H
#define COOP_COMMON_MODLIST_H
#include "names.h"   /* the on-disk names (mod folder, files, window texts) */

#include <string>
#include <vector>
#include <algorithm>   /* T-1238: PluginRowsCut sorts */
#include <cstring>
#include <cstdio>

namespace coopmods {

const unsigned int kModRowsMax      = 1024;   /* per list, on encode and on decode */
const unsigned int kModRowLenMax    = 512;    /* per row, and for the hash */
const size_t       kNamesInHeadline = 3;      /* names per kind in the sentence the player reads */
const size_t       kNamesInDetail   = 12;     /* names per kind in the detail line */
const char* const  kSaltRow         = "coop-test-salt|0|00000000";   /* the made-up mod modfingerprint_salt=1 adds (TEST ONLY) */

struct ModList
{
    int known;                          /* 1 = the game read its own list; 0 = it could not (never compared, never recorded) */
    std::string hash;                   /* the S1 fingerprint, 16 hex - logged, not compared (the rows are) */
    std::vector<std::string> active;    /* "name|version|crc", load order */
    std::vector<std::string> plugins;   /* "dll|crc", sorted */
    /* THE MOD FILES READ IN FULL: "<the mod's row of active>|<checksum of its whole .mod file>". The checksum in the row itself is of the
       file's size and its first and last 64 KB, which the game can read while it waits; this one is read by a worker (settings.cpp) and may
       come later than the list. A mod with no value on either side is compared by its row alone. */
    std::vector<std::string> whole;
    /* a world's list only (mods.txt): */
    int oldForm;    /* made before Kenshi's own files and whole mod files were looked at: neither is compared with it (ModListLearn, ModListAsked) */
    int learned;    /* what the old form lacked was added by the world server, not by an admin's YES: a difference in it is told, never refused (ModListLetIn) */
    ModList() : known(0), oldForm(0), learned(0) {}
};

inline void ModPutU32(std::vector<char>* o, unsigned int v) { char b[4]; std::memcpy(b, &v, 4); o->insert(o->end(), b, b + 4); }
inline void ModPutStr(std::vector<char>* o, const std::string& s)
{
    const size_t n = s.size() > kModRowLenMax ? (size_t)kModRowLenMax : s.size();
    ModPutU32(o, (unsigned int)n);
    o->insert(o->end(), s.begin(), s.begin() + n);
}
inline bool ModGetU32(const std::vector<char>& p, size_t* at, unsigned int* v)
{
    if (*at > p.size() || p.size() - *at < 4) return false;
    std::memcpy(v, &p[*at], 4); *at += 4;
    return true;
}
inline bool ModGetStr(const std::vector<char>& p, size_t* at, std::string* s)
{
    unsigned int n = 0;
    if (!ModGetU32(p, at, &n)) return false;
    if (n > kModRowLenMax || p.size() - *at < (size_t)n) return false;
    s->assign(p.begin() + *at, p.begin() + *at + n); *at += n;
    return true;
}

inline void ModPutRows(std::vector<char>* o, const std::vector<std::string>& v)
{
    const size_t n = v.size() > kModRowsMax ? (size_t)kModRowsMax : v.size();
    ModPutU32(o, (unsigned int)n);
    for (size_t i = 0; i < n; ++i) ModPutStr(o, v[i]);
}
inline bool ModGetRows(const std::vector<char>& p, size_t* at, std::vector<std::string>* v)
{
    unsigned int n = 0;
    if (!ModGetU32(p, at, &n) || n > kModRowsMax) return false;
    for (unsigned int i = 0; i < n; ++i) { std::string s; if (!ModGetStr(p, at, &s)) return false; v->push_back(s); }
    return true;
}
const unsigned int kModKnown = 1u, kModOldForm = 2u, kModLearned = 4u;   /* the first word */
/* APPENDS {u32 flags, str hash, u32 nActive, nActive x str, u32 nPlugins, nPlugins x str, u32 nWhole, nWhole x str} (str = u32 length + bytes). */
inline void ModListEncode(const ModList& m, std::vector<char>* out)
{
    ModPutU32(out, (m.known ? kModKnown : 0u) | (m.oldForm ? kModOldForm : 0u) | (m.learned ? kModLearned : 0u));
    ModPutStr(out, m.hash);
    ModPutRows(out, m.active); ModPutRows(out, m.plugins); ModPutRows(out, m.whole);
}

/* Reads one list at *at and moves *at past it. False - and *m empty with known 0, *at unmoved - for an absent or
   malformed list, which the notebook treats as "not checked" and never as a match. */
inline bool ModListDecode(const std::vector<char>& p, size_t* at, ModList* m)
{
    *m = ModList();
    ModList r;
    size_t k = *at;
    unsigned int flags = 0;
    if (!ModGetU32(p, &k, &flags) || (flags & ~(kModKnown | kModOldForm | kModLearned)) != 0 || !ModGetStr(p, &k, &r.hash)) return false;
    if (!ModGetRows(p, &k, &r.active) || !ModGetRows(p, &k, &r.plugins) || !ModGetRows(p, &k, &r.whole)) return false;
    r.known = (flags & kModKnown) ? 1 : 0; r.oldForm = (flags & kModOldForm) ? 1 : 0; r.learned = (flags & kModLearned) ? 1 : 0;
    *m = r; *at = k;
    return true;
}

/* settings5 fold (review-settings5 4): A ROW WHOSE FILE COULD NOT BE READ NEVER MATCHES ANYTHING - not even another
   unreadable row. Its checksum field is "-1" (the file did not open) or "?" (the mod itself was unreadable, a placeholder
   row "(unreadable mod N)|?|?"). Two games that both failed to read a file have not shown they hold the same file. */
inline bool ModRowComparable(const std::string& row)
{
    const size_t k = row.rfind('|');
    if (k == std::string::npos) return false;
    const std::string c = row.substr(k + 1);
    return !(c.empty() || c == "-1" || c == "?");
}
inline std::string ModRowName(const std::string& row);     /* below */
inline std::string ModLowerAscii(const std::string& s);   /* below */
/* KENSHI'S OWN FOUR DATA FILES, in the order the game loads them (basefiles.h makes their rows). Such a row says "-1" when its game
   cannot judge the file: it could not be read, or its original is not known in that game's version. A game whose file is the
   original has no row for it. */
const size_t kBaseFileCount = 4;
const char* const kBaseFileNames[kBaseFileCount] = { "gamedata.base", "Newwworld.mod", "Dialogue.mod", "rebirth.mod" };
/* a row of the list that is one of the four files, not a mod */
inline int ModRowIsBaseFile(const std::string& row)
{
    const std::string name = ModLowerAscii(ModRowName(row));
    for (size_t i = 0; i < kBaseFileCount; ++i) if (name == ModLowerAscii(kBaseFileNames[i])) return 1;
    return 0;
}
/* A FILE OF THE FOUR THAT EITHER SIDE CANNOT JUDGE IS NOT COMPARED: nobody is turned away or told of a difference over a file whose
   state one side does not know. Unlike a mod's unreadable row, which stays a difference that is let in and named: a player chose their
   mods, not these files. The compares below all judge the four files by ModBaseDiff, which keeps to it, so the door, the notices, the
   mods question and the MODS tab agree. Here for the log: returns 1 and the files' names, lower case, when there are any. */
inline int ModBaseSkips(const ModList& a, const ModList& b, std::vector<std::string>* names)
{
    names->clear();
    for (int side = 0; side < 2; ++side)
    {
        const std::vector<std::string>& v = side ? b.active : a.active;
        for (size_t i = 0; i < v.size(); ++i)
        {
            if (ModRowComparable(v[i]) || !ModRowIsBaseFile(v[i])) continue;
            const std::string name = ModLowerAscii(ModRowName(v[i]));
            if (std::find(names->begin(), names->end(), name) == names->end()) names->push_back(name);
        }
    }
    return names->empty() ? 0 : 1;
}
/* the list's mods, without rows of Kenshi's own files */
inline ModList ModListModsOnly(const ModList& m)
{
    ModList r(m);
    r.active.clear();
    for (size_t i = 0; i < m.active.size(); ++i) if (!ModRowIsBaseFile(m.active[i])) r.active.push_back(m.active[i]);
    return r;
}
/* how many mods the rows are: Kenshi's own files are none */
inline size_t ModRowsCounted(const std::vector<std::string>& rows)
{
    size_t n = 0;
    for (size_t i = 0; i < rows.size(); ++i) if (!ModRowIsBaseFile(rows[i])) ++n;
    return n;
}
/* A mod file read in full while Steam or an editor may write it (it is open to them): the values count only when its size and the time of
   its last write are the same before and after the read. */
inline int ModFileUnchanged(unsigned long long size0, unsigned long long wrote0, unsigned long long size1, unsigned long long wrote1) { return (size0 == size1 && wrote0 == wrote1) ? 1 : 0; }
/* a mod's row of `whole`, or "": the row's own checksum is made at another moment than the whole file's, so the whole one counts only
   beside a row that is of the same file - ofRow is the row's checksum as made from the file the whole one was read from */
inline std::string ModWholeRow(const std::string& row, const std::string& ofRow, const std::string& whole)
{
    return (ModRowComparable(row) && row.compare(row.rfind('|') + 1, std::string::npos, ofRow) == 0) ? row + "|" + whole : std::string();
}
/* The whole values in the greeting: only of a game that has them and is at the title screen. A game whose world runs joined already, and is
   greeting again because its link was lost: what only its whole files show must not turn it away now, so they follow as MOD_WHOLE. */
inline int ModsWholeInGreeting(int ready, int worldRunning) { return (ready && !worldRunning) ? 1 : 0; }
inline ModList ModListForGreeting(const ModList& mine, int wholeToo) { ModList r(mine); if (!wholeToo) r.whole.clear(); return r; }
/* MOD_WHOLE at the world server: one counts per connection; before = how many came on it already */
enum ModWholeTakeVerdict { kMwtIgnore = 0, kMwtRefuse = 1, kMwtTake = 2 };
inline int ModWholeTake(unsigned int before, int admitted, int reads) { return before != 0 ? kMwtIgnore : (admitted && reads) ? kMwtTake : kMwtRefuse; }
/* The mods whose rows are the same and whose files, read in full, are not. */
inline void ModWholeDiff(const ModList& a, const ModList& b, std::vector<std::string>* names)
{
    for (size_t i = 0; i < a.whole.size(); ++i)
    {
        const std::string& w = a.whole[i];
        if (i < b.whole.size() && b.whole[i] == w) continue;   /* the usual case: the same list on both sides */
        const size_t row = w.rfind('|');
        if (row == std::string::npos) continue;
        for (size_t j = 0; j < b.whole.size(); ++j)
        {
            if (b.whole[j].rfind('|') != row || b.whole[j].compare(0, row, w, 0, row) != 0) continue;
            if (b.whole[j] != w) names->push_back(w.substr(0, w.find('|')));
            break;
        }
    }
}
inline int ModBaseDiffers(const ModList& world, const ModList& mine);   /* below */
/* EXACT: the same mods, the same versions and files, the same load order, the same plugin DLLs - and every row readable. Kenshi's own
   files are compared by name, wherever in a hand-edited list their rows stand (ModBaseDiff). */
inline bool ModListSame(const ModList& a, const ModList& b)
{
    if (ModRowsCounted(a.active) != a.active.size() || ModRowsCounted(b.active) != b.active.size())
        return !ModBaseDiffers(a, b) && ModListSame(ModListModsOnly(a), ModListModsOnly(b));
    if (a.active != b.active || a.plugins != b.plugins) return false;
    for (size_t i = 0; i < a.active.size(); ++i) if (!ModRowComparable(a.active[i])) return false;
    for (size_t i = 0; i < a.plugins.size(); ++i) if (!ModRowComparable(a.plugins[i])) return false;
    std::vector<std::string> whole;
    ModWholeDiff(a, b, &whole);
    return whole.empty();
}

/* T-1634 review fold: THE PLUGIN DLL LIST COULD NOT BE READ AT ALL (GameWorld+0x568 unreadable). settings.cpp puts this one row in the
   plugin list then, so a list without its DLLs never passes for a list with none: it matches nothing (its checksum field is "?"), it
   never makes the DLLs of the other side missing or extra, and it is never made a world's list. */
const char* const kModPluginsUnreadRow = "(unreadable plugin list)|?";
inline int ModPluginsUnread(const std::vector<std::string>& v)
{
    for (size_t i = 0; i < v.size(); ++i) if (v[i] == kModPluginsUnreadRow) return 1;
    return 0;
}

inline std::string ModRowName(const std::string& row) { const size_t k = row.find('|'); return k == std::string::npos ? row : row.substr(0, k); }

struct ModDiff
{
    std::vector<std::string> missing;   /* in the world's list, not in this game's */
    std::vector<std::string> extra;     /* in this game's list, not in the world's */
    std::vector<std::string> changed;   /* in both, with another version or another file */
    int orderDiffers;                   /* the same active mods in another load order */
    std::vector<std::string> unreadable;   /* T-247 fold (1680 notice): a slot or a file one side could not read - a placeholder row's own
                                              words "(unreadable mod N)", or the mod whose file could not be read; never missing / extra */
    /* Kenshi's own files, never among the mods above (ModBaseDiff): */
    std::vector<std::string> baseMine;    /* changed in this game, not in the world's list */
    std::vector<std::string> baseWorld;   /* changed in the world's list; this game's is the original, or changed another way */
    ModDiff() : orderDiffers(0) {}
};
inline bool ModRowPlaceholder(const std::string& row);                          /* below (T-247 review fold FIX 3) */
inline std::string ModRowHead(const std::string& row);                         /* below */
inline int ModListDiffersOnlyUnreadable(const ModList& world, const ModList& mine);   /* below (1680) */
inline void ModAddOnce(std::vector<std::string>* v, const std::string& s) { for (size_t i = 0; i < v->size(); ++i) if ((*v)[i] == s) return; v->push_back(s); }

inline int ModIndexOfName(const std::vector<std::string>& rows, const std::string& name)
{
    for (size_t i = 0; i < rows.size(); ++i) if (ModRowName(rows[i]) == name) return (int)i;
    return -1;
}
/* T-247 re-check fold (item 2): THE ROW A PLACEHOLDER STANDS IN FOR - the placeholder at rows[i] takes the place of one row of other
   that rows lacks by name and that lies between the readable rows both lists hold just before and just after the placeholder (the
   list's ends when there is none). Returns that row's index in other (marked in *taken, so two placeholders never take one row), or
   -1: the placeholder took the place of no row there. */
inline int ModPlaceholderStandsFor(const std::vector<std::string>& rows, size_t i, const std::vector<std::string>& other, std::vector<char>* taken)
{
    int lo = -1, hi = (int)other.size();
    for (size_t k = i; k-- > 0; )
    {
        if (ModRowPlaceholder(rows[k])) continue;
        const int at = ModIndexOfName(other, ModRowName(rows[k]));
        if (at >= 0) { lo = at; break; }
    }
    for (size_t k = i + 1; k < rows.size(); ++k)
    {
        if (ModRowPlaceholder(rows[k])) continue;
        const int at = ModIndexOfName(other, ModRowName(rows[k]));
        if (at >= 0) { hi = at; break; }
    }
    for (int j = lo + 1; j < hi; ++j)
        if (!(*taken)[(size_t)j] && !ModRowPlaceholder(other[(size_t)j]) && ModIndexOfName(rows, ModRowName(other[(size_t)j])) < 0) { (*taken)[(size_t)j] = 1; return j; }
    return -1;
}
inline void ModDiffRows(const std::vector<std::string>& world, const std::vector<std::string>& mine, ModDiff* d)
{
    /* T-247 re-check fold (item 2): a row a placeholder on the other side stands in for is neither missing nor extra - the slot is
       named once, as could not be read */
    std::vector<char> worldTaken(world.size(), (char)0), mineTaken(mine.size(), (char)0);
    for (size_t i = 0; i < mine.size(); ++i) if (ModRowPlaceholder(mine[i])) ModPlaceholderStandsFor(mine, i, world, &worldTaken);
    for (size_t i = 0; i < world.size(); ++i) if (ModRowPlaceholder(world[i])) ModPlaceholderStandsFor(world, i, mine, &mineTaken);
    for (size_t i = 0; i < world.size(); ++i)
    {
        if (ModRowPlaceholder(world[i])) { ModAddOnce(&d->unreadable, ModRowName(world[i])); continue; }   /* T-247 fold: a slot that could not be read */
        if (worldTaken[i]) continue;   /* this game's placeholder stands in for it: not "missing" */
        const int j = ModIndexOfName(mine, ModRowName(world[i]));
        if (j < 0) d->missing.push_back(ModRowName(world[i]));
        else if (mine[(size_t)j] != world[i] || !ModRowComparable(world[i]) || !ModRowComparable(mine[(size_t)j]))
        {   /* settings5 fold: an unreadable row is never the same. T-247 re-check fold (item 2): the same mod and version whose file one
               side could not read is "could not be read", never "different version or file" */
            if (ModRowHead(world[i]) == ModRowHead(mine[(size_t)j]) && !(ModRowComparable(world[i]) && ModRowComparable(mine[(size_t)j])))
                ModAddOnce(&d->unreadable, ModRowName(world[i]));
            else d->changed.push_back(ModRowName(world[i]));
        }
    }
    for (size_t i = 0; i < mine.size(); ++i)
    {
        if (ModRowPlaceholder(mine[i])) { ModAddOnce(&d->unreadable, ModRowName(mine[i])); continue; }   /* T-247 fold: never an "extra" mod */
        if (mineTaken[i]) continue;   /* the world's placeholder stands in for it: not "extra" */
        if (ModIndexOfName(world, ModRowName(mine[i])) < 0) d->extra.push_back(ModRowName(mine[i]));
    }
}
/* What differs in Kenshi's own files; one that a side cannot judge is left out (ModBaseSkips), and all of them with a world's list of the
   old form. A file changed on both sides, each in its own way, is the world's: putting the original back would not make this game match,
   the world's file would. */
inline void ModBaseDiff(const ModList& world, const ModList& mine, ModDiff* d)
{
    if (world.oldForm || mine.oldForm) return;
    for (size_t f = 0; f < kBaseFileCount; ++f)
    {
        std::string row[2];
        for (int side = 0; side < 2; ++side)
        {
            const std::vector<std::string>& v = side ? mine.active : world.active;
            for (size_t i = 0; i < v.size() && row[side].empty(); ++i) if (ModLowerAscii(ModRowName(v[i])) == ModLowerAscii(kBaseFileNames[f])) row[side] = ModLowerAscii(v[i]);
        }
        if (row[0] == row[1] || (!row[0].empty() && !ModRowComparable(row[0])) || (!row[1].empty() && !ModRowComparable(row[1]))) continue;
        (row[0].empty() ? d->baseMine : d->baseWorld).push_back(kBaseFileNames[f]);
    }
}
inline int ModBaseDiffers(const ModList& world, const ModList& mine)
{
    ModDiff d;
    ModBaseDiff(world, mine, &d);
    return (d.baseMine.empty() && d.baseWorld.empty()) ? 0 : 1;
}
/* What differs: the WORLD's list against THIS game's. A plugin is named by its DLL. Kenshi's own files are told apart from the mods:
   the mods are compared as if neither list held a row of theirs. */
inline ModDiff ModListDiff(const ModList& world, const ModList& mine)
{
    if (ModRowsCounted(world.active) != world.active.size() || ModRowsCounted(mine.active) != mine.active.size())
    {
        ModDiff m = ModListDiff(ModListModsOnly(world), ModListModsOnly(mine));
        ModBaseDiff(world, mine, &m);
        return m;
    }
    ModDiff d;
    ModDiffRows(world.active, mine.active, &d);
    if (ModPluginsUnread(world.plugins) || ModPluginsUnread(mine.plugins)) ModAddOnce(&d.unreadable, ModRowName(kModPluginsUnreadRow));   /* no DLL is named: none was read on that side */
    else ModDiffRows(world.plugins, mine.plugins, &d);
    /* Load order decides which mod wins where two change the same thing, so the same mods in another order differ too. */
    if (world.active.size() == mine.active.size())
        for (size_t i = 0; i < world.active.size(); ++i)
            if (!ModRowPlaceholder(world.active[i]) && !ModRowPlaceholder(mine.active[i])   /* T-247 fold: a placeholder's slot is not an order */
                && ModRowName(world.active[i]) != ModRowName(mine.active[i])) { d.orderDiffers = 1; break; }
    if (ModListDiffersOnlyUnreadable(world, mine))
    {   /* T-247 fold (1680): every difference is a slot or a file one side could not read - the mod a placeholder stands in for is not
           "missing", and a file that could not be read is not "a different version"; each is named as could not be read */
        for (size_t i = 0; i < d.changed.size(); ++i) ModAddOnce(&d.unreadable, d.changed[i]);
        d.missing.clear(); d.extra.clear(); d.changed.clear(); d.orderDiffers = 0;
    }
    std::vector<std::string> whole;
    ModWholeDiff(world, mine, &whole);
    for (size_t i = 0; i < whole.size(); ++i) ModAddOnce(&d.changed, whole[i]);
    return d;
}

inline std::string ModNames(const std::vector<std::string>& v, size_t cap)
{
    std::string s;
    const size_t n = v.size() < cap ? v.size() : cap;
    for (size_t i = 0; i < n; ++i) { if (i) s += ", "; s += v[i]; }
    if (v.size() > n) { char b[40]; std::sprintf(b, " and %u more", (unsigned int)(v.size() - n)); s += b; }
    return s;
}

/* THE WORDS FOR KENSHI'S OWN FILES (owner 2298 a, word for word): "" when they are the same. A file is in one sentence only. */
inline std::string ModBaseText(const ModDiff& d, size_t cap = kNamesInHeadline)
{
    std::string s;
    if (!d.baseMine.empty()) s = "Your Kenshi's own files are changed: " + ModNames(d.baseMine, cap) + ".";
    if (!d.baseWorld.empty()) s += std::string(s.empty() ? "" : " ") + "This world uses changed Kenshi files: " + ModNames(d.baseWorld, cap) + ".";
    return s;
}
/* do the mods themselves differ? (what could not be read is no such difference) */
inline bool ModsDiffer(const ModDiff& d) { return !d.changed.empty() || !d.missing.empty() || !d.extra.empty() || d.orderDiffers != 0; }

/* T-247 (the approved page, version 3 section 4): THE SENTENCE A GAME TURNED AWAY UNDER "Rejected" READS, on the title screen in the
   MODS DON'T MATCH box. Missing and extra mods are named as the let-in notice names them; a different version is never named (only
   "don't match"); the same mods in another order is its own sentence. */
const char* const kModsRefuseHead = "This world only accepts players whose mods match the world's";
inline std::string ModRefusalModsText(const ModDiff& d)
{
    std::vector<std::string> parts;
    if (d.changed.empty())
    {
        if (!d.missing.empty()) parts.push_back("missing " + ModNames(d.missing, kNamesInHeadline));
        if (!d.extra.empty())   parts.push_back("extra " + ModNames(d.extra, kNamesInHeadline));
        if (parts.empty() && d.orderDiffers) return std::string(kModsRefuseHead) + ". Yours are the same mods in a different order.";
    }
    if (parts.empty()) return "This world only accepts players with its mods. Yours differ.";   /* W59 (owner 2157) */
    std::string s = std::string(kModsRefuseHead) + ". Yours don't:";
    for (size_t i = 0; i < parts.size(); ++i) s += (i ? "; " : " ") + parts[i];
    return s + ".";
}
/* ... and Kenshi's own files: after the mods' sentence, or alone when nothing else turned the game away */
inline std::string ModRefusalText(const ModDiff& d)
{
    const std::string base = ModBaseText(d);
    if (base.empty()) return ModRefusalModsText(d);
    return ModsDiffer(d) ? ModRefusalModsText(d) + " " + base : base;
}

/* THE DETAIL LINE: every kind, its count and up to kNamesInDetail names, then Kenshi's own files in the player's words. Both logs (words1: the notice's second
   paragraph is ModDetailPlayerText below). */
inline std::string ModDetailText(const ModDiff& d)
{
    char b[80];
    std::string s;
    std::sprintf(b, "Details: missing (%u): ", (unsigned int)d.missing.size()); s += b;
    s += d.missing.empty() ? std::string("none") : ModNames(d.missing, kNamesInDetail);
    std::sprintf(b, " | extra (%u): ", (unsigned int)d.extra.size()); s += b;
    s += d.extra.empty() ? std::string("none") : ModNames(d.extra, kNamesInDetail);
    std::sprintf(b, " | different version or file (%u): ", (unsigned int)d.changed.size()); s += b;
    s += d.changed.empty() ? std::string("none") : ModNames(d.changed, kNamesInDetail);
    s += d.orderDiffers ? " | load order: different" : " | load order: same";
    if (!d.unreadable.empty())
    {   /* T-247 fold (1680): only when something could not be read, so every other line reads as before */
        std::sprintf(b, " | could not be read (%u): ", (unsigned int)d.unreadable.size()); s += b;
        s += ModNames(d.unreadable, kNamesInDetail);
    }
    const std::string base = ModBaseText(d, kNamesInDetail);
    return base.empty() ? s : s + " | " + base;
}

/* words1 (owner wording audit 2026-09-27, section 10): the notice's second paragraph in the player's words - one line per
   kind that differs, empty kinds left out, no counts and no "load order: same". */
inline std::string ModDetailPlayerText(const ModDiff& d)
{
    std::string s;
    if (!d.missing.empty()) s += "Missing: " + ModNames(d.missing, kNamesInDetail);
    if (!d.extra.empty())   s += std::string(s.empty() ? "" : "\n") + "Extra: " + ModNames(d.extra, kNamesInDetail);
    if (!d.changed.empty()) s += std::string(s.empty() ? "" : "\n") + "Different version: " + ModNames(d.changed, kNamesInDetail);
    if (d.orderDiffers)     s += std::string(s.empty() ? "" : "\n") + "Load order is different.";
    return s;
}

/* settings5 fold (review-settings5 4): the sentence for a game that could not read its OWN list, when the world has one. */
inline std::string ModUnreadableText()
{
    return "Your game couldn't read its own mod list, so it can't be checked.";
}

/* ---- T-247 (owner decisions 1679, 1680, 1681, 1686, 1692 and "Admins decide", 2026-11-15): THE WORLD'S MOD LIST AND THE DOOR ----
   The world's list is mods.txt in the world's folder. Nothing records one by itself, in a new world or an old one (T-1634, owner 2177):
   it is set by an admin's or the host's YES on the mods question (ModsAskDecide below) or USE MY MODS FOR THIS WORLD - one request, the
   world server writes the asker's greeting list - or by a hand edit; deleting the file gives the world no list again. "No list" (no
   mods.txt: nobody's mods are checked) is NOT "a list of no mods" (known=1 and no rows: set by an admin running none, checked like any
   list) - the file format (ModListFromText), the decision below and the offline suite keep them apart. A mods.txt that is there but
   cannot be used (ModListTextBad) checks nobody either, but it is not "no list": an admin is asked in words of its own (ModsTellAdminOf),
   and only an admin's request writes over it, once the unusable file is kept beside it.
   DIFFERENT MODS (the world rule "modcheck", GAME OPTIONS' MODS tab): Accepted lets a differing game in with the
   notice; Rejected (the default, owner 2162) turns it away - except (1680) a game whose only differences are files one side could not read, and (1686) a
   proven admin or the owner (the owner password, or the admin password with the person on the admin list, shown at the door), who
   is let in and told why. Nobody already connected is ever disconnected when the list or the setting changes (1681). */
enum ModsHelloVerdict
{
    kModsHelloAdmitUnchecked   = 0,   /* mods.txt is held by another program: let in unchecked, nothing written (T-1280) */
    kModsHelloMatch            = 1,
    kModsHelloNoList           = 2,   /* the world has no list: nobody's mods are checked (admins are told) */
    kModsHelloRefuseDiffers    = 4,   /* Rejected: readable, differs, not only unreadable files, not a proven admin */
    kModsHelloRefuseUnreadable = 5,   /* Rejected: this game's OWN list unreadable, not a proven admin */
    kModsHelloAdmitDiffers     = 6,   /* Accepted (or 1680: only unreadable files differ): let in and warned */
    kModsHelloAdmitUnreadable  = 7,   /* Accepted: this game's OWN list unreadable - let in, shown the plain notice */
    kModsHelloAdmitAdmin       = 9    /* Rejected: differs (or its own list unreadable), a proven admin or the owner - let in, told why (1686) */
};
enum ModsMismatchPolicy { kModsMismatchWarn = 0, kModsMismatchRefuse = 1 };   /* DIFFERENT MODS: Accepted / Rejected */
const char* const kModsRuleKey = "modcheck";          /* the world rule (rules.txt, OPTIONS): "accepted" / "rejected"; absent = the host never picked = rejected */
const char* const kModsRuleAccepted = "accepted";
const char* const kModsRuleRejected = "rejected";
inline bool ModsRuleValueOk(const std::string& v) { return v == kModsRuleAccepted || v == kModsRuleRejected; }
/* T-1634 (owner 2162): only a stored "accepted" lets a differing game in; the menu's default (panelstatus.h OptDefs) is the same answer */
inline int ModsPolicyOfRule(const std::string& v) { return v == kModsRuleAccepted ? kModsMismatchWarn : kModsMismatchRefuse; }
inline const char* ModsPolicyWord(int policy) { return policy == kModsMismatchRefuse ? "Rejected" : "Accepted"; }

/* 1680: the two lists differ ONLY where a file could not be read - the same mods and plugin DLLs in the same order, every row's
   name and version the same, and each row whose checksum differs (or is unreadable) unreadable on at least one side. Two identical
   readable lists are not "only unreadable" (they match). */
inline std::string ModRowHead(const std::string& row) { const size_t k = row.rfind('|'); return k == std::string::npos ? row : row.substr(0, k); }
inline int ModRowsOnlyUnreadable(const std::vector<std::string>& a, const std::vector<std::string>& b, int* anyUnreadable)
{
    if (a.size() != b.size()) return 0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        if (ModRowHead(a[i]) != ModRowHead(b[i])) return 0;
        const bool ca = ModRowComparable(a[i]), cb = ModRowComparable(b[i]);
        if (ca && cb) { if (a[i] != b[i]) return 0; continue; }
        *anyUnreadable = 1;
    }
    return 1;
}
/* T-247 review fold (FIX 3): a PLACEHOLDER row - an active slot whose mod could not be read at all (settings.cpp writes
   "(unreadable mod N)|?|?"). Its name is not a mod's name: it may stand for any mod, or for a base or the mod's own entry the other
   side leaves out, so it is never a real missing or extra mod. */
inline bool ModRowPlaceholder(const std::string& row)
{
    static const char kHead[] = "(unreadable mod ";
    const size_t h = sizeof(kHead) - 1;
    return row.size() >= h + 4 && row.compare(0, h, kHead) == 0 && row.compare(row.size() - 4, 4, "|?|?") == 0;
}
inline int ModRowsHavePlaceholder(const std::vector<std::string>& v)
{
    for (size_t i = 0; i < v.size(); ++i) if (ModRowPlaceholder(v[i])) return 1;
    return 0;
}
/* 1680 with placeholder rows on either side: the two lists line up when every readable row pairs with the other side's row of the same
   name and version (equal, or unreadable on one side) in the same order, and each placeholder takes the place of one row of the other
   side (any row, or another placeholder) or of none. Rows are at most kModRowsMax a side. */
inline int ModRowsAlignPlaceholders(const std::vector<std::string>& a, const std::vector<std::string>& b)
{
    const size_t na = a.size(), nb = b.size(), w = nb + 1;
    std::vector<char> r((na + 1) * w, (char)0);
    r[0] = 1;
    for (size_t i = 0; i <= na; ++i)
        for (size_t j = 0; j <= nb; ++j)
        {
            if (!r[i * w + j]) continue;
            const bool pa = i < na && ModRowPlaceholder(a[i]), pb = j < nb && ModRowPlaceholder(b[j]);
            if (pa) r[(i + 1) * w + j] = 1;
            if (pb) r[i * w + j + 1] = 1;
            if (i < na && j < nb)
            {
                bool ok = pa || pb;
                if (!ok && ModRowHead(a[i]) == ModRowHead(b[j]))
                    ok = !(ModRowComparable(a[i]) && ModRowComparable(b[j])) || a[i] == b[j];
                if (ok) r[(i + 1) * w + j + 1] = 1;
            }
        }
    return r[na * w + nb] ? 1 : 0;
}
/* the plugin DLLs of the two sides: a side whose plugin list could not be read at all differs only by that */
inline int ModPluginsOnlyUnreadable(const std::vector<std::string>& a, const std::vector<std::string>& b, int* anyUnreadable)
{
    if (ModPluginsUnread(a) || ModPluginsUnread(b)) { *anyUnreadable = 1; return 1; }
    return ModRowsOnlyUnreadable(a, b, anyUnreadable);
}
inline int ModListDiffersOnlyUnreadable(const ModList& world, const ModList& mine)
{
    if (!world.known || !mine.known) return 0;
    if (ModRowsCounted(world.active) != world.active.size() || ModRowsCounted(mine.active) != mine.active.size())   /* a slot that could not be read is a mod's: it never stands in for one of Kenshi's own files */
        return (!ModBaseDiffers(world, mine) && ModListDiffersOnlyUnreadable(ModListModsOnly(world), ModListModsOnly(mine))) ? 1 : 0;
    std::vector<std::string> whole;
    ModWholeDiff(world, mine, &whole);
    if (!whole.empty()) return 0;
    int any = 0;
    if (ModRowsHavePlaceholder(world.active) || ModRowsHavePlaceholder(mine.active))
    {   /* T-247 review fold (FIX 3): a placeholder on either side is "unreadable", never a real missing / extra mod */
        if (!ModRowsAlignPlaceholders(world.active, mine.active) || !ModPluginsOnlyUnreadable(world.plugins, mine.plugins, &any)) return 0;
        return 1;
    }
    if (!ModRowsOnlyUnreadable(world.active, mine.active, &any) || !ModPluginsOnlyUnreadable(world.plugins, mine.plugins, &any)) return 0;
    return any;
}
/* THE WORLD'S LIST AND WHAT IT DID NOT ALWAYS HOLD. A mods.txt of the old form (no form= line) was made before Kenshi's own files and whole
   mod files were looked at. Everybody is judged by it as before, and it takes the new form without anybody being asked or turned away:
   - an admin (the host is one) whose game matches it, with Kenshi's own files unchanged, gives it what it lacks (ModListLearn, by the world
     server). Nobody said YES to that, so a difference seen only by what it learned is told and never refused (ModListLetIn);
   - an admin whose own Kenshi files are changed is asked the mods question about them (ModListAsked). Until a YES the old form stays;
   - a YES writes a list of the new form, and all of it is enforced. */
/* the part of a list (the world's own or a game's) that counts for a refusal: all of it, or without what the world's list learned */
inline ModList ModListEnforced(const ModList& world, const ModList& m)
{
    if (!world.learned) return m;
    ModList r(ModListModsOnly(m));
    r.whole.clear();
    return r;
}
/* what a game is turned away for: a difference seen only by what the list learned is no reason and is not named as one */
inline ModDiff ModRefusalDiff(const ModList& world, const ModList& mine) { return ModListDiff(ModListEnforced(world, world), ModListEnforced(world, mine)); }
/* a game that differs from the list and is let in under Rejected all the same: only files one side could not read differ (1680), or only
   what the list learned */
inline int ModListLetIn(const ModList& world, const ModList& mine)
{
    if (!world.known || !mine.known) return 0;
    if (!world.learned) return ModListDiffersOnlyUnreadable(world, mine);
    const ModList w(ModListEnforced(world, world)), m(ModListEnforced(world, mine));
    return (ModListSame(w, m) || ModListDiffersOnlyUnreadable(w, m)) ? 1 : 0;
}
/* the list an admin is compared with and asked about: one of the old form is of a world of unchanged Kenshi files */
inline ModList ModListAsked(const ModList& world)
{
    if (!world.oldForm) return world;
    ModList r(ModListModsOnly(world));
    r.oldForm = 0;
    return r;
}
/* An admin's game matches the world's list: the list takes from it what it lacks. 1 = the list is another one now and is to be written.
   setter: the list was set by this player - only they fill in a list that an admin said YES to before all of their files were read, since
   what it holds is enforced; a learned list takes a missing value from any admin. A value that is there is never replaced. */
inline int ModListLearn(ModList* world, const ModList& mine, int setter)
{
    if (!world->known || !mine.known || !ModListSame(ModListAsked(*world), mine)) return 0;
    int news = 0;
    if (world->oldForm)
    {
        ModList r(ModListAsked(*world));
        for (size_t i = mine.active.size(); i-- > 0; ) if (ModRowIsBaseFile(mine.active[i])) r.active.insert(r.active.begin(), mine.active[i]);   /* "-1": this game cannot judge the file, so it stays unchecked. A release that knows no such rows (0.5.2) takes each for a mod and refuses everybody */
        r.learned = 1;
        *world = r;
        news = 1;
    }
    if (!world->learned && !setter) return news;
    for (size_t i = 0; i < mine.whole.size() && world->whole.size() < kModRowsMax; ++i)
    {
        const size_t row = mine.whole[i].rfind('|');
        int have = 0;
        for (size_t j = 0; j < world->whole.size() && !have; ++j) have = (world->whole[j].rfind('|') == row && world->whole[j].compare(0, row, mine.whole[i], 0, row) == 0) ? 1 : 0;
        if (have || std::find(world->active.begin(), world->active.end(), mine.whole[i].substr(0, row)) == world->active.end()) continue;
        world->whole.push_back(mine.whole[i]);
        news = 1;
    }
    return news;
}
/* how many mod files the world's list holds in full and this game has not said */
inline size_t ModWholeUnsaid(const ModList& world, const ModList& mine)
{
    size_t n = 0;
    for (size_t i = 0; i < world.whole.size(); ++i)
    {
        const size_t row = world.whole[i].rfind('|');
        int said = 0;
        for (size_t j = 0; j < mine.whole.size() && !said; ++j) said = (mine.whole[j].rfind('|') == row && mine.whole[j].compare(0, row, world.whole[i], 0, row) == 0) ? 1 : 0;
        if (!said) ++n;
    }
    return n;
}
/* T-247 review fold (FIX 3): a list USE MY MODS may make the world's - read whole, no active slot unreadable (a placeholder row) and the
   plugin DLLs read (T-1634). A list with one would become a world's list no game can match (decision 1698's sentence answers it, 1699's
   log line names the part). An unjudged row of Kenshi's own files does not count against it: it is written as it is, and the world then
   does not check that file. The world's earlier row for it is not kept: it would turn players away over a file the setter's game knows
   nothing about, though they asked for their own list. */
inline int ModListReadableWhole(const ModList& m) { return (m.known && !ModRowsHavePlaceholder(m.active) && !ModPluginsUnread(m.plugins)) ? 1 : 0; }
/* THE DECISION AT A GREETING. listKnown = this game read its own list; haveList = the world has a list (mods.txt read, known=1 -
   a list of no mods included); provenAdmin = the owner or a listed admin proven at its door; sameAsList = ModListSame;
   letIn = ModListLetIn; policy = DIFFERENT MODS. */
inline int ModsHelloDecideWorld(int listKnown, int haveList, int provenAdmin, int sameAsList, int letIn, int policy)
{
    if (!haveList) return kModsHelloNoList;
    if (!listKnown) return policy == kModsMismatchWarn ? kModsHelloAdmitUnreadable : (provenAdmin ? kModsHelloAdmitAdmin : kModsHelloRefuseUnreadable);
    if (sameAsList) return kModsHelloMatch;
    if (policy == kModsMismatchWarn || letIn) return kModsHelloAdmitDiffers;
    return provenAdmin ? kModsHelloAdmitAdmin : kModsHelloRefuseDiffers;
}
/* T-246 fold (review item 7): the "differs, let in" line and modsAdmittedDiffers count only a game actually admitted (after
   the lobby, the profile pick and the lifetime limit). */
inline int ModsCountAdmittedDiffers(int verdict, int admitted)
{
    return (admitted && (verdict == kModsHelloAdmitDiffers || verdict == kModsHelloAdmitUnreadable || verdict == kModsHelloAdmitAdmin)) ? 1 : 0;
}
/* A CONNECTED game against a list just set (1681: never a disconnect, under either value) - what it and every game are told. */
enum ModsRecheckVerdict { kMrNotChecked = 0, kMrMatch = 1, kMrDiffers = 2, kMrUnreadable = 3 };
inline int ModsRecheck(int haveList, const ModList& world, const ModList& peer)
{
    if (!haveList) return kMrNotChecked;
    if (!peer.known) return kMrUnreadable;
    return ModListSame(world, peer) ? kMrMatch : kMrDiffers;
}
/* USE MY MODS FOR THIS WORLD (an admin's request; the world server's answer): 0 = written, else why not. */
enum ModsSetVerdict { kMsSet = 0, kMsNotAdmin = 1, kMsOwnUnreadable = 2, kMsFileHeld = 3, kMsNoList = 4 };
inline int ModsSetDecide(int askerAdmin, int haveGreetingList, int greetingKnown, int fileHeld)
{
    if (!askerAdmin) return kMsNotAdmin;
    if (!haveGreetingList) return kMsNoList;
    if (!greetingKnown) return kMsOwnUnreadable;
    if (fileHeld) return kMsFileHeld;
    return kMsSet;
}

/* T-246 (owner decision 200, exact words): THE NOTICE A JOINER LET IN WITH OTHER MODS READS, once, in its world. The kinds that
   apply, in this order, joined by "; " - up to kNamesInHeadline names each, then "and N more" (ModNames). The same mods in
   another order and nothing else is its own sentence. */
const char* const kModsWarnTitle = "MODS DON'T MATCH";   /* owner 200 - panelstatus.h NoticeTitle keys it on the two starts below */
/* T-246 fold (owner 201, 2026-09-29: "you can just keep it simple and say mods don't match"): the plain notice - for a version
   difference, anything that cannot be named, and a game whose own list could not be read. */
inline std::string ModWarnPlainText()
{
    return "Your mods don't match the world's. You can play, but some things may look or work differently for you.";
}
/* "Your mods don't match the world's: missing A; extra B." - the named part a notice opens with ("" when nothing can be named: a
   version difference, an unreadable list, nothing named). */
inline std::string ModWarnNamed(const ModDiff& d)
{
    if (!d.changed.empty()) return std::string();   /* T-246 fold: a version difference is never named to the player; the logs' ModDetailText names it */
    std::vector<std::string> parts;
    if (!d.missing.empty()) parts.push_back("missing " + ModNames(d.missing, kNamesInHeadline));
    if (!d.extra.empty())   parts.push_back("extra " + ModNames(d.extra, kNamesInHeadline));
    /* T-247 fold (1680); owner 1708 (2026-11-16, "just tell them how many mods can't be read... naming it is counterproductive"): the
       player is told only HOW MANY could not be read, never which slot or file - the log lines (ModDetailText) keep the names */
    if (!d.unreadable.empty())
    {
        char nb[48];
        std::sprintf(nb, "%u mod%s could not be read", (unsigned int)d.unreadable.size(), d.unreadable.size() == 1 ? "" : "s");
        parts.push_back(nb);
    }
    if (parts.empty()) return std::string();
    std::string s = "Your mods don't match the world's:";
    for (size_t i = 0; i < parts.size(); ++i) s += (i ? "; " : " ") + parts[i];
    return s + ".";
}
/* What a notice, the admin's notice and the mods question open with: the mods' sentence when there is anything to say of them, then
   Kenshi's own files. sayOrder: the same mods in another order have a sentence of their own. */
inline std::string ModWarnOpening(const ModDiff& d, int sayOrder)
{
    const std::string base = ModBaseText(d);
    if (!base.empty() && !ModsDiffer(d) && d.unreadable.empty()) return base;
    std::string s = ModWarnNamed(d);
    if (s.empty()) s = (sayOrder && d.orderDiffers && d.changed.empty()) ? "Your mods are the same as the world's but in a different order." : "Your mods don't match the world's.";
    return base.empty() ? s : s + " " + base;
}
inline std::string ModWarnText(const ModDiff& d) { return ModWarnOpening(d, 1) + " You can play, but some things may look or work differently for you."; }
/* T-246 fold (owner 201): the notice for a WELCOME that says "let in, differs" - plain when this game's own list could not be
   read or the notebook sent no list to compare with. */
inline std::string ModWarnNoticeText(int ownKnown, int haveWorld, const ModDiff& d)
{
    return (!ownKnown || !haveWorld) ? ModWarnPlainText() : ModWarnText(d);
}

/* ---- T-246 fold (review items 3, 5, 6): THE NOTICE'S LIFE IN THE GAME, as pure steps (store.cpp ModsWarnTick drives the UI) ----
   pending = waiting for the world; said = told this stay ("once"); showing = on screen. Never on screen with the host-left
   window: it is not raised while that window is up, and one already up is taken down and HELD (pending again) until that
   window goes. A notice that cannot be built is retried for kModsNoticeRetryMs from its first failure, then dropped.
   T-246 fold 2: "said" is marked when a notice is SHOWN (item 3), and the retry budget does not run while the notice is held
   behind the host-left window (item 5: holding / holdFrom, ModsNoticeHold). */
/* T-1634 - WHAT WAITS (what) decides who may see it when it is shown (ModsAskDecide): a list changed while this game plays, a join with
   mods that differ, a join of an admin into a world with no list. asking = what is on screen is THE MODS QUESTION, not the notice;
   asked = the question was shown this stay ("once per join"); showWhat = the `what` of the one on screen. */
enum ModsNoticeWhat { kMwChange = 0, kMwJoinDiffers = 1, kMwJoinNoList = 2, kMwJoinUnreadable = 3 };   /* kMwJoinUnreadable: a join of an admin into a world whose list cannot be read */
struct ModsNoticeState
{
    std::string pending, said, showing;
    int up, failing, holding;
    int what, showWhat, asking, asked;
    int back;   /* a question taken down unanswered waits to come back (T-1634) */
    unsigned int failFirstAt, holdFrom;
    ModsNoticeState() : up(0), failing(0), holding(0), what(kMwChange), showWhat(kMwChange), asking(0), asked(0), back(0), failFirstAt(0), holdFrom(0) {}
};
const unsigned int kModsNoticeRetryMs = 10000;
enum ModsNoticeAct { kMnNothing = 0, kMnShow = 1, kMnClose = 2, kMnYield = 3 };
/* A new stay (back at the title): forget what was said and any failures. A window still up is closed by the tick. */
inline void ModsNoticeNewStay(ModsNoticeState* s) { s->pending.clear(); s->said.clear(); s->failing = 0; s->failFirstAt = 0; s->holding = 0; s->holdFrom = 0; s->what = kMwChange; s->asked = 0; s->back = 0; }
/* A WELCOME's verdict. differs=1: queue the text unless it was shown this stay, is already waiting or is on screen (1 queued,
   0 not). differs=0 (match, recorded, not checked): a pending notice is dropped (2 if one was, else 0); one already on screen
   stays until its OK. T-246 fold 2 (item 3): queuing does not mark it said - a notice dropped before it was shown (a later
   match, or given up after 10 s) is queued again by a later identical WELCOME. T-1634: `what` = ModsNoticeWhat; a list changed while a
   join's text still waits stays a join's (the player has not been asked yet), now one that differs; a player asked already this stay (on
   HOST GAME, before the join) is told of the change instead. */
inline int ModsNoticeOnWelcome(ModsNoticeState* s, int differs, const std::string& text, int what = kMwJoinDiffers)
{
    if (!differs) { const int had = s->pending.empty() ? 0 : 2; s->pending.clear(); s->failing = 0; s->holding = 0; return had; }
    if (text == s->said || text == s->pending || (s->up && text == s->showing)) return 0;
    s->what = (what == kMwChange && !s->pending.empty() && s->what != kMwChange && !s->asked) ? (int)kMwJoinDiffers : what;
    s->pending = text; s->failing = 0; s->holding = 0;
    return 1;
}
/* T-246 fold 2 (item 5): called every tick BEFORE ModsNoticeStep. While a pending notice waits behind the host-left window the
   retry budget is paused: the time held is added to failFirstAt when the hold ends. now = GetTickCount (wraps). */
inline void ModsNoticeHold(ModsNoticeState* s, int hostLeftUp, unsigned int now)
{
    const int held = (hostLeftUp && !s->up && !s->pending.empty()) ? 1 : 0;
    if (held && !s->holding) { s->holding = 1; s->holdFrom = now; }
    else if (!held && s->holding) { s->holding = 0; if (s->failing) s->failFirstAt += (unsigned int)(now - s->holdFrom); }
}
inline int ModsNoticeStep(const ModsNoticeState& s, int okClicked, int inWorld, int hostLeftUp, int worldReady)
{
    if (s.up)
    {
        if (okClicked || !inWorld) return kMnClose;
        return hostLeftUp ? kMnYield : kMnNothing;
    }
    return (!s.pending.empty() && !hostLeftUp && inWorld && worldReady) ? kMnShow : kMnNothing;
}
/* After the window was closed: a yield puts the text back to wait until the host-left window is gone. T-1634: a question taken down that
   way (or because the list it asks about was changed, ModsAskAgain) was not answered, so it may be asked again - also when a newer text
   has come to wait meanwhile, or when a re-link's WELCOME drops the waiting text and the same words come again (they do not count as said). */
inline void ModsNoticeClosed(ModsNoticeState* s, int yielded)
{
    if (yielded && s->pending.empty()) { s->pending = s->showing; s->what = s->showWhat; }
    else if (yielded && s->asking) s->what = kMwJoinDiffers;
    if (yielded && s->asking) { s->asked = 0; s->said.clear(); s->back = 1; }
    s->up = 0; s->asking = 0; s->showing.clear();
}
/* T-1634: what waited is not shown (ModsAskDecide said nothing) */
inline void ModsNoticeDrop(ModsNoticeState* s) { s->pending.clear(); s->failing = 0; s->holding = 0; }
/* T-1634: the world's list matches this game's own - the difference is over: what waits about it is dropped and what was said about it is
   forgotten, so the same difference made again is told again. Never called for a list that still differs: a re-link repeats nothing. */
inline void ModsNoticeMatched(ModsNoticeState* s) { ModsNoticeDrop(s); s->said.clear(); }
/* After a show attempt (built=1: on screen). 0 shown (the first time: now it is said), 3 shown AGAIN after a hold behind the
   host-left window (T-246 fold 2 item 6: not a second "once") or a question back after it was taken down unanswered, 1 try again later, 2 given up (the pending text dropped). now =
   a millisecond tick that wraps (GetTickCount). asking = 1: what was built is the mods question (T-1634). */
inline int ModsNoticeShown(ModsNoticeState* s, int built, unsigned int now, int asking = 0)
{
    if (built)
    {
        const int again = (s->pending == s->said || (asking && s->back)) ? 1 : 0;
        s->back = 0;
        s->up = 1; s->showing = s->pending; s->said = s->pending; s->pending.clear(); s->failing = 0; s->holding = 0;
        s->showWhat = s->what; s->asking = asking; if (asking) s->asked = 1;
        return again ? 3 : 0;
    }
    if (!s->failing) { s->failing = 1; s->failFirstAt = now; }
    if ((unsigned int)(now - s->failFirstAt) >= kModsNoticeRetryMs) { s->pending.clear(); s->failing = 0; return 2; }
    return 1;
}

/* THE WORLD'S mods.txt: "known=1", "hash=..", "by=<who set it>", "at=<YYYY-MM-DD>", then one "a=<row>" per active mod and one
   "p=<row>" per plugin DLL. "form=2" (no such line = the old form), "learned=1" and one "w=<row>|<checksum>" per mod file read in full are of
   the new form; a build that does not know them passes over them and writes the old form - but it takes an a= row of Kenshi's own files
   for a mod, and so refuses every game under Rejected while one stands there. A row holding a line break is not written (a mod name never holds one). known=1 with no rows is a list of
   no mods - never the same as no file. */
inline std::string ModsOneLine(const std::string& s) { std::string o; for (size_t i = 0; i < s.size(); ++i) o += (s[i] == '\r' || s[i] == '\n') ? ' ' : s[i]; return o; }
inline std::string ModListToText(const ModList& m, const std::string& by, const std::string& at)
{
    std::string s = "# the world's mod list: set by an admin in the game, or edited here by hand. Delete this file and nobody's mods are checked until an admin sets the list again.\n";   /* owner 2172: the header word for word; ModListFromText skips every '#' line, so a file with an older header reads the same */
    s += std::string("known=") + (m.known ? "1" : "0") + "\n";
    s += "hash=" + m.hash + "\n";
    if (!by.empty()) s += "by=" + ModsOneLine(by) + "\n";
    if (!at.empty()) s += "at=" + ModsOneLine(at) + "\n";
    if (!m.oldForm) s += "form=2\n";
    if (m.learned) s += "learned=1\n";
    for (size_t i = 0; i < m.active.size(); ++i)
        if (m.active[i].find_first_of("\r\n") == std::string::npos) s += "a=" + m.active[i] + "\n";
    for (size_t i = 0; i < m.plugins.size(); ++i)
        if (m.plugins[i].find_first_of("\r\n") == std::string::npos) s += "p=" + m.plugins[i] + "\n";
    for (size_t i = 0; i < m.whole.size(); ++i)
        if (m.whole[i].find_first_of("\r\n") == std::string::npos) s += "w=" + m.whole[i] + "\n";
    return s;
}
/* the UTF-8 byte-order mark some text editors put at a file's start: 3 bytes to pass over, else 0 */
inline size_t ModsBomLen(const std::string& t) { return t.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0; }
/* False (and *m empty) unless the text says known=1 - such a file holds no list that can be used (ModListTextBad says why). by / at: who set it and
   when ("" when the file names nobody - a hand-made file). */
inline bool ModListFromText(const std::string& t, ModList* m, std::string* by = 0, std::string* at = 0)
{
    *m = ModList();
    if (by) by->clear();
    if (at) at->clear();
    ModList r;
    r.oldForm = 1;
    std::vector<std::string> whole;
    std::string rb, ra;
    int sawKnown = 0;
    size_t pos = ModsBomLen(t);
    while (pos < t.size())
    {
        size_t e = t.find('\n', pos);
        if (e == std::string::npos) e = t.size();
        std::string line = t.substr(pos, e - pos);
        pos = e + 1;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        if (line.empty() || line[0] == '#') continue;
        if (line.compare(0, 6, "known=") == 0) { r.known = (line.substr(6) == "1") ? 1 : 0; sawKnown = 1; }
        else if (line.compare(0, 5, "hash=") == 0) r.hash = line.substr(5);
        else if (line.compare(0, 3, "by=") == 0) rb = line.substr(3);
        else if (line.compare(0, 3, "at=") == 0) ra = line.substr(3);
        else if (line.compare(0, 2, "a=") == 0) { if (r.active.size() < kModRowsMax) r.active.push_back(line.substr(2)); }
        else if (line.compare(0, 2, "p=") == 0) { if (r.plugins.size() < kModRowsMax) r.plugins.push_back(line.substr(2)); }
        else if (line == "form=2") r.oldForm = 0;
        else if (line == "learned=1") r.learned = 1;
        else if (line.compare(0, 2, "w=") == 0) { if (whole.size() < kModRowsMax) whole.push_back(line.substr(2)); }
    }
    if (!sawKnown || !r.known) return false;
    if (r.oldForm) r.learned = 0;
    else for (size_t i = 0; i < whole.size(); ++i)   /* a value counts only beside its mod's row: a row changed by hand leaves the old one behind */
        if (ModRowComparable(whole[i]) && std::find(r.active.begin(), r.active.end(), whole[i].substr(0, whole[i].rfind('|'))) != r.active.end()) r.whole.push_back(whole[i]);
    *m = r;
    if (by) *by = rb;
    if (at) *at = ra;
    return true;
}
const char* const kModsBadEmpty = "it is empty";
/* T-1634: why a mods.txt that IS there gives no list, for the log ("" = it gives one). Only a file that is not there is "no list". */
inline std::string ModListTextBad(const std::string& raw)
{
    ModList m;
    if (ModListFromText(raw, &m)) return std::string();
    const std::string t = raw.substr(ModsBomLen(raw));
    if (t.find_first_not_of(" \t\r\n") == std::string::npos) return kModsBadEmpty;
    if (t.compare(0, 6, "known=") == 0 || t.find("\nknown=") != std::string::npos) return "its known= line does not say 1";
    return "it has no known=1 line";
}
/* WHAT AN ADMIN IS ASKED ABOUT AT ITS JOIN when the world has no list to check with: that there is none, or that the one there cannot be
   read. held = another program has the file, so its text was not seen: nothing is asked, since the list in it may be good and YES could not
   write it; the next join reads it again. bad = ModListTextBad of a text read whole. An empty file holds nothing to be read: not asked. */
enum ModsTellAdmin { kMtNothing = 0, kMtNoList = 1, kMtUnreadable = 2 };
inline int ModsTellAdminOf(int haveList, int held, const std::string& bad)
{
    if (haveList || held) return kMtNothing;
    if (bad.empty()) return kMtNoList;
    return bad == kModsBadEmpty ? kMtNothing : kMtUnreadable;
}
/* WHAT THE ASKER OF USE MY MODS WAS SHOWN, sent with the request: "none", "unreadable", or "list-" and a number made of every row. The world
   server makes the same of the file as it is then and writes only when the two are equal, so nobody replaces a list they were not shown.
   Made of the list's wire form, so a row cut there is the same on both sides; who set the list and when is no part of it. Nor is what a
   list takes by itself (ModListLearn): a list that does so while its question is up is still the one the player was shown. */
inline std::string ModsShownOf(int haveList, int unreadable, const ModList& list)
{
    if (!haveList) return unreadable ? "unreadable" : "none";
    const ModList all(ModListAsked(list));
    ModList rows(all);
    rows.learned = 0; rows.whole.clear(); rows.active.clear();
    for (size_t i = 0; i < all.active.size(); ++i) if (!ModRowIsBaseFile(all.active[i]) || ModRowComparable(all.active[i])) rows.active.push_back(all.active[i]);
    std::vector<char> b;
    ModListEncode(rows, &b);
    unsigned long long h = 14695981039346656037ULL;   /* FNV-1a, 64 bits */
    for (size_t i = 0; i < b.size(); ++i) { h ^= (unsigned long long)(unsigned char)b[i]; h *= 1099511628211ULL; }
    char c[32]; std::sprintf(c, "list-%016llx", h);
    return c;
}
/* an asker that says nothing (no game of this protocol) is never taken at its word */
inline int ModsSetMatchesShown(const std::string& shown, const std::string& now) { return (!shown.empty() && shown == now) ? 1 : 0; }
/* "2026-11-15" -> "15 Nov" (the MODS tab's date); anything else is shown as written. */
inline std::string ModsDateShown(const std::string& at)
{
    static const char* const mon[12] = { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    if (at.size() != 10 || at[4] != '-' || at[7] != '-') return at;
    for (size_t i = 0; i < 10; ++i) if (i != 4 && i != 7 && (at[i] < '0' || at[i] > '9')) return at;
    const int mm = (at[5] - '0') * 10 + (at[6] - '0'), dd = (at[8] - '0') * 10 + (at[9] - '0');
    if (mm < 1 || mm > 12 || dd < 1 || dd > 31) return at;
    char b[16]; std::sprintf(b, "%d %s", dd, mon[mm - 1]);
    return b;
}

/* ---- T-247 (the approved page, version 3): THE WORDS A PLAYER READS ABOUT THE WORLD'S LIST ---- */
/* section 5: an admin or the owner let in under Rejected with mods that differ */
inline std::string ModAdminLetInText(const ModDiff& d, int ownKnown)
{
    return (ownKnown ? ModWarnOpening(d, 0) : std::string("Your mods don't match the world's."))
         + " You got in as an admin. Change the world's list in GAME OPTIONS > MODS.";
}
/* section 3: an admin joining a world with no list, once, whose own list cannot be read whole - any other admin is asked (T-1634, owner 2178) */
inline std::string ModNoListAdminText() { return "This world has no mod list yet, so mods aren't checked. Set it in GAME OPTIONS > MODS."; }
/* the question's first line in a world whose list cannot be read; shown in that box only */
inline std::string ModListUnreadableText() { return "This world's mod list can't be read, so mods aren't checked."; }
/* section 7 (version 2 section 5): the world's list changed while this game plays - told once. Also a difference found while it plays, when its
   mod files had not all been read at its greeting. The last sentence only where the next join is refused: policy = ModsNextJoinPolicy. */
inline int ModsNextJoinPolicy(int policy, int admin, const ModList& world, const ModList& mine)
{
    return (policy == kModsMismatchRefuse && !admin && !ModListLetIn(world, mine)) ? (int)kModsMismatchRefuse : (int)kModsMismatchWarn;
}
inline std::string ModChangedMatchText(const std::string& by) { return "The world's mod list was changed by " + (by.empty() ? std::string("an admin") : by) + ". Your mods match."; }
inline std::string ModChangedDiffersText(const ModDiff& d, int ownKnown, int policy)
{
    const std::string base = ownKnown ? ModWarnText(d) : ModWarnPlainText();
    return policy == kModsMismatchRefuse ? base + " This world rejects players whose mods differ: you'll be turned away next time." : base;
}
/* ---- T-1634 (owner decisions 2171, 2173, 2177, 2178): THE MODS QUESTION ----
   One box, three questions, for a game that is an admin or the host when it is shown: its mods differ from the world's list, the world
   has no list, or its list cannot be read. YES sends USE MY MODS FOR THIS WORLD; NO and the X change nothing; the tick keeps this computer
   from asking any of them about this world again. It takes the MODS DON'T MATCH notice's place for that player (and the no-list chat line's), under either value of DIFFERENT
   MODS; it lives in the notice's own steps (ModsNoticeState). Decided when it is to be shown, so standing that came or went while it waited
   counts. */
struct ModsAskFacts
{
    int what;            /* ModsNoticeWhat */
    int standingKnown;   /* the world server has said on this link whether this game is an admin */
    int admin;           /* it is one now (the host's game included) */
    int ticked;          /* "Don't ask again for this world" is stored on this computer for this world */
    int asked;           /* the question was already shown this stay */
    int ownWhole;        /* this game read every row of its own list (ModListEveryRowRead) */
    int worldKnown;      /* the world's list, or that there is none, came on this link */
    int haveList;        /* the world has a list */
    int same;            /* ... and this game's matches it */
    int editorOpen;      /* the character editor is open (a new world, a new character): the question waits until it is closed */
    ModsAskFacts() : what(kMwChange), standingKnown(0), admin(0), ticked(0), asked(0), ownWhole(0), worldKnown(0), haveList(0), same(0), editorOpen(0) {}
};
enum ModsAskVerdict { kMqWait = 0, kMqNothing = 1, kMqNotice = 2, kMqAskDiffers = 3, kMqAskNoList = 4, kMqAskUnreadable = 5 };
/* YES must leave this game matching the list it set: a mod's row whose file could not be read matches nothing, its own copy included */
inline int ModListEveryRowRead(const ModList& m) { return (ModListReadableWhole(m) && ModListSame(m, m)) ? 1 : 0; }
inline int ModsAskDecide(const ModsAskFacts& f)
{
    if (f.what == kMwChange) return (f.admin && f.worldKnown && f.haveList && f.same) ? kMqNothing : kMqNotice;   /* the list changed while it plays: today's notice, unless this admin's own YES has just ended the difference */
    if (!f.standingKnown || !f.worldKnown) return kMqWait;
    if (!f.admin) return f.what == kMwJoinDiffers ? kMqNotice : kMqNothing;
    if (f.ticked || f.asked) return kMqNothing;
    if (f.haveList ? f.same != 0 : f.what == kMwJoinDiffers) return kMqNothing;   /* what it was to say is no longer so */
    if (!f.ownWhole) return f.what == kMwJoinUnreadable ? kMqNothing : kMqNotice;   /* its YES would be refused, and there is no chat line for a list that cannot be read */
    if (f.editorOpen) return kMqWait;
    return f.haveList ? kMqAskDiffers : f.what == kMwJoinUnreadable ? kMqAskUnreadable : kMqAskNoList;
}
inline const char* ModsAskVerdictWord(int v)
{
    return v == kMqWait ? "wait" : v == kMqNothing ? "nothing" : v == kMqNotice ? "the notice" : v == kMqAskDiffers ? "the question (the mods differ)"
         : v == kMqAskNoList ? "the question (the world has no list)" : v == kMqAskUnreadable ? "the question (the world's list can't be read)" : "?";
}
/* the notice's words for the standing it is shown under: a game that is no longer an admin did not "get in as an admin" */
inline std::string ModsNoticeWordsNow(const std::string& pending, int admin, int ownKnown, int haveWorld, const ModDiff& d)
{
    return (!admin && pending.find(" You got in as an admin.") != std::string::npos) ? ModWarnNoticeText(ownKnown, haveWorld, d) : pending;
}
/* while the question is up: does what it asks still hold? kMoEnded = nothing is left to ask (the lists match now, or the list that
   differed was deleted). kMoAskAgain = the world's list is another one now and differs too (listChanged: not the one the box is about, or
   there was none): the player has not seen it, so YES must not replace it. askedNoList: the box says there is no list, or that it can't be read. */
enum ModsAskOverVerdict { kMoHolds = 0, kMoEnded = 1, kMoAskAgain = 2 };
inline int ModsAskOver(int askedNoList, int worldKnown, int haveList, int same, int listChanged)
{
    if (!worldKnown) return kMoHolds;
    if (!haveList) return askedNoList ? kMoHolds : kMoEnded;
    if (same) return kMoEnded;
    return (askedNoList || listChanged) ? kMoAskAgain : kMoHolds;
}
/* YES (or the MODS tab's) was not taken: the file says something else than this player was shown. What it says now came with the answer and
   is asked about as if for the first time - also when this world is ticked (back), since it was the player who asked. toAsk = 0: it now
   says this player's own mods, so nothing is asked. A MODS DON'T MATCH notice that is up with the same words is no question: it does not
   count as asked, and the question follows its OK. */
inline void ModsNoticeReask(ModsNoticeState* s, int toAsk)
{
    ModsNoticeDrop(s);
    s->said.clear();
    if (!s->asking) s->showing.clear();
    s->asked = 0;
    s->back = toAsk ? 1 : 0;
}
/* THE PRESS. YES is checked again when it is pressed; NO and the X send nothing. */
enum ModsAskAnswer { kMaNone = 0, kMaNo = 1, kMaYes = 2, kMaClose = 3 };
/* the box is closed unanswered and asked again with the new names: also when YES was pressed for the older list. NO and the X are answers. */
inline int ModsAskAgain(int over, int answer) { return (over == kMoAskAgain && (answer == kMaNone || answer == kMaYes)) ? 1 : 0; }
/* a player whose admin standing has ended still sends: the world server's own answer says that only an admin can do that */
enum ModsAskPressVerdict { kMpNothing = 0, kMpSend = 1, kMpNotInWorld = 2, kMpNoLink = 3 };
inline int ModsAskPress(int answer, int inWorld, int linkUp)
{
    if (answer != kMaYes) return kMpNothing;
    if (!inWorld) return kMpNotInWorld;
    if (!linkUp) return kMpNoLink;
    return kMpSend;
}
/* the words, one set for each question (owner 2171, 2173, 2178: word for word) */
struct ModsAskWords { std::string title, line1, line2; };
inline ModsAskWords ModsAskWordsOf(int verdict, const ModDiff& d)
{
    ModsAskWords w;
    if (verdict == kMqAskNoList)
    {
        w.title = "WORLD'S MODS";
        w.line1 = "This world has no mod list yet, so mods aren't checked.";
        w.line2 = "Use your mods as the world's list?";
        return w;
    }
    if (verdict == kMqAskUnreadable)
    {
        w.title = "WORLD'S MODS";
        w.line1 = ModListUnreadableText();
        w.line2 = "Use your mods as the world's list?";
        return w;
    }
    w.title = kModsWarnTitle;
    w.line1 = ModWarnOpening(d, 0);
    w.line2 = "Replace the world's mod list with yours?";
    return w;
}
/* THE QUESTION ON HOST GAME: the same box, asked when HOST is pressed, before the world server is started. Everything it needs is on
   this computer then: this game's own list, the world's mods.txt and the world's id (world.txt, for the tick). The host is the world's
   owner, so nobody has to say whether this player is an admin. YES is written into the world's mods.txt before the world server starts
   (as HOST writes its rules.txt), so the world has its list before any game can connect; NO writes nothing. Either way it is not asked
   again in the game in that stay. It is left to the question in the game when this press starts no world server (startsServer 0: a world
   running already, or a press about to be refused), when the world's id is not known, or when another program holds mods.txt. */
struct ModsTitleFacts
{
    int startsServer;   /* this press starts the world's own server on this computer */
    int idKnown;        /* the world's id was read from its world.txt */
    int held;           /* mods.txt is there and could not be opened or read */
    int ticked;         /* "Don't ask again for this world" is stored on this computer for this world */
    int ownWhole;       /* this game read every row of its own list (ModListEveryRowRead) */
    int haveList;       /* mods.txt gives a list */
    int same;           /* ... and this game's matches it */
    int tell;           /* ModsTellAdminOf: with no list to use, what there is to ask about */
    ModsTitleFacts() : startsServer(0), idKnown(0), held(0), ticked(0), ownWhole(0), haveList(0), same(0), tell(kMtNothing) {}
};
/* a ModsAskVerdict: one of the three questions = the box goes up on HOST GAME; anything else = the press goes on without it, and
   the question in the game decides by its own rules (kMqWait = it could not be decided here) */
inline int ModsTitleAskDecide(const ModsTitleFacts& f)
{
    if (!f.startsServer || !f.idKnown || f.held) return kMqWait;
    if (!f.haveList && f.tell == kMtNothing) return kMqNothing;
    ModsAskFacts a;
    a.what = f.haveList ? kMwJoinDiffers : f.tell == kMtUnreadable ? kMwJoinUnreadable : kMwJoinNoList;
    a.standingKnown = 1; a.admin = 1; a.worldKnown = 1;
    a.ticked = f.ticked; a.ownWhole = f.ownWhole; a.haveList = f.haveList; a.same = f.same;
    return ModsAskDecide(a);
}
inline int ModsAskIsQuestion(int verdict) { return (verdict == kMqAskDiffers || verdict == kMqAskNoList || verdict == kMqAskUnreadable) ? 1 : 0; }
/* while the box is up on HOST GAME: NO and YES let the press go on; the X and Escape answer nothing - back to HOST GAME, nothing is
   started and the next HOST asks again; screenStands 0 = HOST GAME is not under it any more, so it goes unanswered */
enum ModsTitleStepVerdict { kMtsStay = 0, kMtsGo = 1, kMtsBack = 2, kMtsDrop = 3 };
inline int ModsTitleStep(int answer, int screenStands)
{
    if (!screenStands) return kMtsDrop;
    if (answer == kMaNo || answer == kMaYes) return kMtsGo;
    return answer == kMaClose ? kMtsBack : kMtsStay;
}
/* the answer used, when the world server is about to be started. YES replaces only what its player was shown (as ModsSetMatchesShown
   for a request in the game): a mods.txt that says something else by then, or is held, is left and the question comes in the game; so is one whose world a
   world server runs by then (held = either). */
enum ModsTitleUseVerdict { kMtuAskInGame = 0, kMtuDone = 1, kMtuWrite = 2 };
inline int ModsTitleUse(int answer, int sameWorld, int held, const std::string& shown, const std::string& now)
{
    if (!sameWorld) return kMtuAskInGame;
    if (answer == kMaNo) return kMtuDone;
    if (answer != kMaYes || held || !ModsSetMatchesShown(shown, now)) return kMtuAskInGame;
    return kMtuWrite;
}
/* a list as the world server holds it once a greeting carried it: rows cut at the wire's limits. False = it does not come through whole. */
inline bool ModListAsSent(const ModList& m, ModList* out)
{
    std::vector<char> b;
    ModListEncode(m, &b);
    size_t at = 0;
    return ModListDecode(b, &at, out);
}
const char* const kModsAskTickText = "Don't ask again for this world";
const char* const kModsAskNoText = "NO";
const char* const kModsAskYesText = "YES";

/* T-247 (owner 1699): WHICH PART OF THIS GAME'S OWN MOD LIST COULD NOT BE READ - settings.cpp ComputeFingerprint's failure points, kept
   for the log line a refused USE MY MODS FOR THIS WORLD writes (log only, no player-facing words). The list is "unreadable" (known=0, the
   refusal's case) when the active list cannot be read at all; one unreadable slot or plugin list leaves it readable ("?" rows), but never
   whole (ModListReadableWhole). */
struct ModsReadFacts
{
    int noWorld;              /* GameWorldGlobal not in the address table: nothing was read */
    int activeWhole;          /* GameWorld+0x528, the whole active list, unreadable */
    int activeEmpty;          /* the active list read with no rows (it always holds the base mods) */
    std::vector<int> slots;   /* active slots that could not be read (i=N) */
    int pluginsUnreadable;    /* GameWorld+0x568, the installed list the plugin DLLs come from, unreadable (plugins=-1) */
    ModsReadFacts() : noWorld(0), activeWhole(0), activeEmpty(0), pluginsUnreadable(0) {}
};
inline std::string ModsUnreadablePartsText(const ModsReadFacts& f)
{
    std::vector<std::string> p;
    if (f.noWorld) p.push_back("GameWorldGlobal not in the address table");
    if (f.activeWhole) p.push_back("active list GameWorld+0x528 unreadable");
    if (f.activeEmpty) p.push_back("active list read with no rows");
    for (size_t i = 0; i < f.slots.size(); ++i) { char b[48]; std::sprintf(b, "active i=%d unreadable", f.slots[i]); p.push_back(b); }
    if (f.pluginsUnreadable) p.push_back("plugins=-1, GameWorld+0x568 unreadable");
    if (p.empty()) return "the failed part was not recorded";
    std::string s;
    for (size_t i = 0; i < p.size(); ++i) s += (i ? "; " : "") + p[i];
    return s;
}
inline std::string ModsUseRefusedLine(const ModsReadFacts& f) { return "[MODS] USE MY MODS refused: own mod list unreadable (" + ModsUnreadablePartsText(f) + ")"; }
/* the same mods in another order and nothing else - the refusal's and the MODS tab's own sentence, and where T-1375's PUT MY MODS IN THE
   WORLD'S ORDER button goes (modorder.h; on the MODS DON'T MATCH box - ui.cpp) */
inline bool ModsOrderOnly(const ModDiff& d) { return d.changed.empty() && d.missing.empty() && d.extra.empty() && d.unreadable.empty() && d.baseMine.empty() && d.baseWorld.empty() && d.orderDiffers; }
/* the MODS tab's lines: " - " drawn as an em dash (U+2014 is inside the fonts' 8127-8217 range, panelstatus.h's note on kenshi_fonts.xml);
   the page's '>' in "GAME OPTIONS > MODS" stays ASCII (U+203A is outside that range) */
const char* const kModsDash = " \xE2\x80\x94 ";
/* the MODS tab (section 1): the world's list line and this game's line */
inline std::string ModsWorldLine(int haveList, const ModList& w, const std::string& by, const std::string& at, int byIsMe)
{
    if (!haveList) return "World's mods: none set \xE2\x80\x94 mods aren't checked. An admin can set them below.";
    const std::string who = byIsMe ? std::string("you") : by;
    std::string tail;
    if (!who.empty())
    {
        tail = std::string(kModsDash) + "set by " + who;
        if (!at.empty()) tail += ", " + ModsDateShown(at);
    }
    if (ModRowsCounted(w.active) == 0 && w.plugins.empty()) return "World's mods: no mods" + tail;
    char b[64]; std::sprintf(b, "World's mods: %u mods, %u plugins", (unsigned)ModRowsCounted(w.active), (unsigned)w.plugins.size());
    return b + tail;
}
inline std::string ModsYourLine(int haveList, const ModList& w, const ModList& mine)
{
    if (!haveList) return std::string();
    if (!mine.known) return "Your mods: differ";
    if (ModListSame(w, mine)) return "Your mods: match";
    const ModDiff d = ModListDiff(w, mine);
    if (!ModsDiffer(d) && d.unreadable.empty() && !(d.baseMine.empty() && d.baseWorld.empty()))
    {   /* the mods match, so "Your mods: differ" would be untrue. One line that does not wrap: one sentence, two names (panelfit.h kLayOptionsWorld) */
        ModDiff one(d);
        if (!one.baseWorld.empty()) one.baseMine.clear();
        return ModBaseText(one, 2);
    }
    if (ModsOrderOnly(d)) return "Your mods: same mods, different order";   /* T-1375 (built separately) puts its PUT MY MODS IN THE WORLD'S ORDER button under this line */
    std::vector<std::string> parts;
    if (d.changed.empty())
    {
        if (!d.missing.empty()) parts.push_back("missing " + ModNames(d.missing, kNamesInHeadline));
        if (!d.extra.empty())   parts.push_back("extra " + ModNames(d.extra, kNamesInHeadline));
    }
    std::string s = "Your mods: differ";
    for (size_t i = 0; i < parts.size(); ++i) s += (i ? std::string("; ") : std::string(kModsDash)) + parts[i];
    return s;
}
/* T-247 (the approved page, version 2 sections 1-2 and version 3 section 4): the words of the MODS tab's button and of the two boxes */
const char* const kModsUseHover = "Makes your mods the world's mod list.\nPlayers already connected stay.";   /* the button's hover note: two lines of at most 60 */
const char* const kModsAskTitle = "WORLD'S MODS";
const char* const kModsAskText = "Replace the world's mod list with yours? Players already connected stay.";
const char* const kModsAdminJoinTitle = "JOIN AS ADMIN";   /* the MODS DON'T MATCH box's button and the box it opens */
const char* const kModsAdminJoinLine = "Enter this world's admin password.";
const char* const kModsAdminWrongLine = "That isn't this world's admin password.";

/* ---- T-318 (2026-09-30): WHICH RE_Kenshi.json ROWS ARE PLUGIN DLLs OF THIS GAME ----
   The plugin half of the list is the DLLs named in the available mods' RE_Kenshi.json files. Only RE_Kenshi reads those files
   and loads those DLLs, so a row is a plugin of this game ONLY while RE_Kenshi is loading plugins in this process. Without it
   (the mod started by SharedWastelandsLoader.dll; RE_Kenshi.dll not loaded, or the game started with --norekenshi) a RE_Kenshi.json
   names nothing that runs - a leftover from a player who once had RE_Kenshi is not a mod difference - and its rows are left out.
   Our OWN mod's rows are left out always, whoever loads them: SharedWastelands.dll and test DLLs such as KenshiCoopHello.dll are the
   co-op build, whose sameness is the protocol number and the same-build check (T-64), never a player's mod difference. Every
   other mod's rows are counted exactly as before while RE_Kenshi loads plugins.
   T-1238 (2026-11-14): a "Plugins" row counts only while its mod is TICKED (in the active list): RE_Kenshi loads a mod's
   Plugins DLLs only when it is ticked, and its PreloadPlugins DLLs while it is merely available (run T2383, Confirmed), so a
   "PreloadPlugins" row keeps counting for every available mod. */
const char* const kOwnModName = swnames::kModNameLower;   /* our mod's name in Kenshi's mod list, lower case (it is compared lower-cased) */
const char* const kOwnModDll  = swnames::kPluginDllLower;   /* our DLL, whichever mod's RE_Kenshi.json names it (a second copy of the mod) */
enum PluginRowVerdict { kPluginRowCounted = 0, kPluginRowOwnMod = 1, kPluginRowNoReKenshi = 2, kPluginRowNotTicked = 3 };

inline std::string ModLowerAscii(const std::string& s)
{
    std::string o(s);
    for (size_t i = 0; i < o.size(); ++i) if (o[i] >= 'A' && o[i] <= 'Z') o[i] = (char)(o[i] - 'A' + 'a');
    return o;
}
inline std::string ModBaseNameOf(const std::string& p)
{
    const size_t k = p.find_last_of("\\/");
    return k == std::string::npos ? p : p.substr(k + 1);
}
/* one RE_Kenshi.json row: modName = the mod whose folder holds the file, dll = the name as the file writes it,
   isPreloadKey = 1 for a "PreloadPlugins" row and 0 for a "Plugins" row, modTicked = 1 when the mod is in the active list */
inline int PluginRowDecide(int reKenshiLoadsPlugins, const std::string& modName, const std::string& dll, int isPreloadKey, int modTicked)
{
    if (ModLowerAscii(modName) == kOwnModName) return kPluginRowOwnMod;
    if (ModLowerAscii(ModBaseNameOf(dll)) == kOwnModDll) return kPluginRowOwnMod;
    if (!reKenshiLoadsPlugins) return kPluginRowNoReKenshi;
    if (!isPreloadKey && !modTicked) return kPluginRowNotTicked;
    return kPluginRowCounted;
}
/* T-1238 (way 5, 2026-11-15): THE DLL FILE NAME OF ONE RE_Kenshi.json ROW. A name whose base name has no '.' gets ".dll"
   added (KEP's own json names "kep-core-preload-x64" with no ending, so the row read checksum -1 on every game; the same
   files under another mod's json, named with ".dll", read a real checksum - report 2026-11-05, Seen). The row always reads
   "<name>.dll|<crc>"; a name that already has an ending ("x.dll", "x.asi") is kept as written. Folders before the base
   name are kept: "sub/x" -> "sub/x.dll". */
inline std::string PluginDllFileName(const std::string& jsonName)
{
    const std::string base = ModBaseNameOf(jsonName);
    if (base.empty() || base.find('.') != std::string::npos) return jsonName;
    return jsonName + ".dll";
}
/* T-1238 (way 6, 2026-11-15): THE PLUGIN ROWS THE LIST COMPARES. fullRows are "dll|crc|key|mod"; each is cut to "dll|crc"
   (which mod carries the file is detail), then sorted and de-duplicated, so one DLL named by two mods' jsons is ONE row -
   a game holding both mods and a game holding one of them list the same plugin. */
inline void PluginRowsCut(const std::vector<std::string>& fullRows, std::vector<std::string>* out)
{
    out->clear();
    for (size_t r = 0; r < fullRows.size(); ++r)
    {
        const std::string& row = fullRows[r];
        const size_t p1 = row.find('|');
        const size_t p2 = (p1 == std::string::npos) ? std::string::npos : row.find('|', p1 + 1);
        out->push_back(p2 == std::string::npos ? row : row.substr(0, p2));
    }
    std::sort(out->begin(), out->end());
    out->erase(std::unique(out->begin(), out->end()), out->end());
}
inline const char* PluginRowWhy(int verdict)
{
    if (verdict == kPluginRowOwnMod) return "our own mod's file (the same-build check covers it, not the mod list)";
    if (verdict == kPluginRowNoReKenshi) return "RE_Kenshi is not loading plugins in this game, so its RE_Kenshi.json loads nothing";
    if (verdict == kPluginRowNotTicked) return "its mod is not ticked, and RE_Kenshi loads a mod's Plugins DLLs only when it is ticked";
    return "counted";
}
/* Is `arg` one of the process's arguments? The command line split as Windows splits it (spaces and tabs outside double quotes,
   the quotes dropped), argument 0 (the exe) skipped, an exact case-sensitive match - RE_Kenshi's dllmain.cpp compares
   "--norekenshi" the same way (wcscmp over CommandLineToArgvW, from argument 1). Backslash-quote escapes are not decoded; the
   one flag asked for holds neither (Read). */
inline bool CmdLineHasArg(const std::string& cmd, const char* arg)
{
    std::string cur;
    bool inQuote = false, any = false;
    int index = 0;
    for (size_t i = 0; i <= cmd.size(); ++i)
    {
        const bool end = (i == cmd.size());
        const char c = end ? ' ' : cmd[i];
        if (!end && c == '"') { inQuote = !inQuote; any = true; continue; }
        if (end || (!inQuote && (c == ' ' || c == '\t')))
        {
            if (any)
            {
                if (index > 0 && cur == arg) return true;
                ++index; cur.clear(); any = false;
            }
            continue;
        }
        cur += c; any = true;
    }
    return false;
}
/* RE_Kenshi loads plugins in this game: its DLL is loaded in THIS process (moduleLoaded - asked of the running process,
   never a file on disk: the benches keep RE_Kenshi.dll.off and a player may keep a leftover RE_Kenshi.dll outside
   Plugins_x64.cfg) and the game was not started with --norekenshi (RE_Kenshi then returns before loading anything). */
inline int ReKenshiLoadsPlugins(int moduleLoaded, int noReKenshiFlag) { return (moduleLoaded && !noReKenshiFlag) ? 1 : 0; }

}   /* namespace coopmods */

#endif
