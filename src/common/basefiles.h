/* src/common/basefiles.h - KENSHI'S OWN FOUR DATA FILES IN THE SAME-MODS CHECK.
 *
 * gamedata.base, Newwworld.mod, Dialogue.mod and rebirth.mod stand in <game>\data and are loaded by every game, in that order, before
 * any mod. A game whose four files are the untouched ones adds NOTHING to its mod list, so its list, its hash and every world's
 * stored list (mods.txt) are the same as for a game that does not look at them. A changed file adds a row in the mods' own shape,
 * "<file name>|0|<crc>", at the START of the active list (the load order), so the join decision, the mods question and USE MY MODS
 * (modlist.h) handle it as they handle a mod. The words do not: it is never named or counted as one (modlist.h ModBaseText).
 *
 * WHAT IS COUNTED: a file that differs from the known original, and only in a game whose originals are known (BaseFilesWhyUnknown).
 * A file nothing can be said of - another edition's or version's that differs, or one that cannot be read - is a row "<file name>|0|-1":
 * the compares leave that file out, whatever the other side has (modlist.h ModBaseSkips), so it refuses nobody, and a world's list made
 * by such a game does not check it.
 *
 * THE WHOLE FILE IS READ: the mods' own checksum (settings.cpp FileCrc32) covers a file's size and its first and last 64 KB, which
 * would miss a number changed in the middle of a 12 MB file.
 *
 * Pure: no global, no operating-system call. The plugin (settings.cpp) reads the files; the offline suite runs every rule here.
 * C++03 (VS2010 v100).
 */
#ifndef COOP_COMMON_BASEFILES_H
#define COOP_COMMON_BASEFILES_H

#include <string>
#include <vector>
#include <cstdio>
#include "modlist.h"   /* kBaseFileNames, ModRowName, ModRowIsBaseFile */

namespace coopmods {

/* The untouched files: the CRC-32 (zip's) and the size of the whole file. From the Steam game, build 13871665 (1.0.68, one download for
   every language); their SHA-1 are the ones Steam's own manifest of that download names. In the order the game loads them. */
struct BaseFileKnown { const char* name; unsigned int crc; unsigned int size; };
const BaseFileKnown kBaseFiles[kBaseFileCount] =
{
    { kBaseFileNames[0], 0x5cb952f9u, 4653867u },
    { kBaseFileNames[1], 0xd48e2c19u, 2016808u },
    { kBaseFileNames[2], 0x66846108u, 11891341u },
    { kBaseFileNames[3], 0x9d794527u, 4029941u }
};

/* The running executable (addrtable.h AddrFingerprint) */
const char* const kExeSteam1068 = "6602D59D-0232D000-BBA641C8-02304800";
const char* const kExeSteam1065 = "65D604D7-0232C000-B914BEE3-02303600";
/* Are this game's originals the ones above? "" = yes, else why not, for the log. RE_Kenshi runs a 1.0.65 executable on the files of an
   installed 1.0.68, which it leaves in the game's folder: steam1068Beside = the kenshi_x64.exe there is Steam's 1.0.68. A 1.0.65 without
   it may be a real 1.0.65 install, whose files were never seen. A 1.0.68 kept as kenshi_x64_vanilla.exe proves nothing: an older
   RE_Kenshi made that copy, and it can be left over beside a real 1.0.65. */
inline const char* BaseFilesWhyUnknown(const std::string& exeFingerprint, int steam1068Beside)
{
    if (exeFingerprint == kExeSteam1068) return "";
    if (exeFingerprint == kExeSteam1065) return steam1068Beside ? "" : "the originals of an installed 1.0.65 are not known";
    return "the originals of this version of the game are not known";
}

/* The CRC-32 of a file read in pieces */
struct BaseCrc
{
    unsigned int tab[256];
    unsigned int c;
    BaseCrc() : c(0xFFFFFFFFu)
    {
        for (unsigned int i = 0; i < 256; ++i) { unsigned int v = i; for (int k = 0; k < 8; ++k) v = (v & 1) ? (0xEDB88320u ^ (v >> 1)) : (v >> 1); tab[i] = v; }
    }
    void Add(const unsigned char* p, size_t n) { unsigned int v = c; for (size_t i = 0; i < n; ++i) v = tab[(v ^ p[i]) & 0xFF] ^ (v >> 8); c = v; }
    unsigned int Value() const { return c ^ 0xFFFFFFFFu; }
};

/* One file as it was read (read = 0: it could not be) */
struct BaseFileSeen
{
    int read;
    unsigned int crc;
    unsigned long long size;
    BaseFileSeen() : read(0), crc(0), size(0) {}
};
enum BaseFileState { kBaseOriginal = 0, kBaseChanged = 1, kBaseNotCounted = 2, kBaseUnread = 3 };
/* A file equal to the known original is the original in every edition */
inline int BaseFileJudge(size_t file, const BaseFileSeen& s, int originalsKnown)
{
    if (!s.read) return kBaseUnread;
    if (s.crc == kBaseFiles[file].crc && s.size == (unsigned long long)kBaseFiles[file].size) return kBaseOriginal;
    return originalsKnown ? kBaseChanged : kBaseNotCounted;
}
inline std::string BaseFileCrcText(unsigned int crc) { char b[16]; std::sprintf(b, "%08x", crc); return b; }

/* The files that are not the original put into this game's list: a row each in *rows, and the same text in *canon, which the hash is made
   of. Called before any mod is added. Four originals leave both as they were. Returns how many files are changed. */
inline int BaseFilesAdd(const BaseFileSeen* seen, int originalsKnown, std::string* canon, std::vector<std::string>* rows)
{
    int n = 0;
    for (size_t i = 0; i < kBaseFileCount; ++i)
    {
        const int st = BaseFileJudge(i, seen[i], originalsKnown);
        if (st == kBaseOriginal) continue;
        const std::string row = std::string(kBaseFiles[i].name) + "|0|" + (st == kBaseChanged ? BaseFileCrcText(seen[i].crc) : std::string("-1"));
        *canon += row + ";";
        rows->push_back(row);
        if (st == kBaseChanged) ++n;
    }
    return n;
}

/* The one log line of a start: each file, its checksum and what it counts as; the size too when it is not the original, so that a bug
   report from another edition gives both numbers of the table above. why = BaseFilesWhyUnknown. */
inline std::string BaseFilesLine(const BaseFileSeen* seen, const std::string& why)
{
    std::string s = "[MODS] the game's own data files:";
    for (size_t i = 0; i < kBaseFileCount; ++i)
    {
        const int st = BaseFileJudge(i, seen[i], why.empty() ? 1 : 0);
        s += std::string(" ") + kBaseFiles[i].name + "=" + (st == kBaseUnread ? std::string("?") : BaseFileCrcText(seen[i].crc));
        char b[40]; std::sprintf(b, "%llu bytes", seen[i].size);
        s += st == kBaseOriginal ? std::string("(original)")
           : st == kBaseChanged ? std::string("(CHANGED, ") + b + ")"
           : st == kBaseUnread ? std::string("(not counted: it could not be read)")
           : "(not counted: " + why + ", " + b + ")";
    }
    return s;
}

/* For the log: the files of the four that these two lists leave out of the compare, "" = none */
inline std::string BaseFilesSkippedText(const ModList& a, const ModList& b)
{
    if (a.oldForm || b.oldForm) return "; Kenshi's own files are not checked: the world's list is of the old form";
    std::vector<std::string> names;
    return ModBaseSkips(a, b, &names) ? "; not checked, a game could not judge it: " + ModNames(names, kBaseFileCount) : std::string();
}
/* The names PUT MY MODS IN THE WORLD'S ORDER looks for in Kenshi's list files (modorder.h ModsOrderApply): the world's mods. The four
   files stand in neither list file and always load first. */
inline std::vector<std::string> ModsOrderNames(const std::vector<std::string>& worldRows)
{
    std::vector<std::string> v;
    for (size_t i = 0; i < worldRows.size(); ++i) if (!ModRowIsBaseFile(worldRows[i])) v.push_back(ModRowName(worldRows[i]));
    return v;
}

}   /* namespace coopmods */

#endif
