/* src/common/modskeep.h - KEEPING A mods.txt THAT GIVES NO LIST before an admin's list takes its place.
 *
 * A copy beside it: <file>.refused, or <file>.refused-<unix seconds> when that name is taken - the names a damaged area record is kept
 * under. A copy, so a write that then fails leaves the file where it was; never over a file already there; and none is made when a copy
 * of the same bytes is there already, so a write that fails again and again leaves one. Used by the world server and the offline suite.
 * C++03 (VS2010 v100).
 */
#ifndef SW_MODSKEEP_H
#define SW_MODSKEEP_H

#include <cstdio>
#include <string>
#include "fileprobe.h"
#include "../coop-plugin/u8file.h"

namespace modskeep {

struct Kept
{
    int ok;               /* a copy of the file's bytes is beside it: it may be written over */
    int made;             /* ... made now (0 = it was there already) */
    std::string path;     /* the copy (or, when ok is 0, the name that could not be made; "" = the file itself could not be read) */
    unsigned long err;    /* why not, when ok is 0 */
    Kept() : ok(0), made(0), err(0) {}
};
inline bool SameBytes(const coopstore::FileProbe& a, const std::string& path)
{
    if (path.empty()) return false;
    const coopstore::FileProbe b = coopstore::ProbeFile(path);
    return b.kind == coopstore::kFileReadable && b.bytes == a.bytes;
}
/* lastKept: the copy the last call named ("" = none); .refused may hold an earlier file, so that one is looked at too */
inline Kept Keep(const std::string& path, const std::string& lastKept, long long nowUnix)
{
    Kept k;
    const coopstore::FileProbe now = coopstore::ProbeFile(path);
    if (now.kind != coopstore::kFileReadable) { k.err = now.err; return k; }
    const std::string first = path + ".refused";
    if (SameBytes(now, first)) { k.ok = 1; k.path = first; return k; }
    if (SameBytes(now, lastKept)) { k.ok = 1; k.path = lastKept; return k; }
    k.path = first;
    if (coopstore::ProbeFile(first).kind != coopstore::kFileAbsent) { char b[32]; std::sprintf(b, "-%lld", nowUnix); k.path += b; }
    if (U8CopyFile(path.c_str(), k.path.c_str(), TRUE) != 0) { k.ok = 1; k.made = 1; }   /* TRUE: never over a file already there */
    else k.err = (unsigned long)::GetLastError();
    return k;
}

}   /* namespace modskeep */

#endif
