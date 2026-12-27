// May the mod call into a Character pointer it stored earlier? Pure (no includes): spawn.cpp's LiveCharacter and the offline
// suite include this one header.
// A stored pointer is only as good as the moment it was stored: the engine frees characters when their zone unloads or they
// are destroyed, and the memory is reused. A call such as Character::worldPosition makes a virtual call through the object at
// +0x448, so on a freed pointer it can run another object's code (a record's destructor), and the engine later frees that
// record a second time. LiveCharacter asks, in the same frame as the call:
//   plausible     - the pointer is readable and starts with a vtable inside the game exe;
//   retired       - the mod's registry has withdrawn it (P034 / the destroy hook);
//   worldUp       - a GameWorld exists (the engine's handle registry needs one);
//   gotHandle     - the object's own engine handle (+0x58) reads as a CHARACTER handle;
//   storedSame    - that handle's SERIAL is the one the mod's registry stored when it registered this address (true when
//                   the registry stored none): a different character built at a reused address gets a new serial and fails
//                   it. The index is not compared - it can change for the same character (a move between squads); a live
//                   answer with the same serial and another index re-notes the stored handle (Renote);
//   doomed        - the engine accepted a destroy of this address with this same handle (it waits on the kill list);
//   onMain        - the handle registry is asked only on the main thread; off it (the engine's combat / hit / medical
//                   detours) a pointer that passed every check above is used without the registry's answer (kUnasked);
//   resolvedSelf  - the engine's registry resolves that handle to this very address;
//   resolvedOther - it resolves to a DIFFERENT live character (the bytes here name another object);
//   inUpdateList  - the address is in the engine's active-character set (pointer compare, never a dereference); the second
//                   witness P034 also uses, because a live character's handle can fail to resolve (P034 falseGone).
#ifndef LIVECHAR_H
#define LIVECHAR_H
namespace livechar {
enum Verdict
{
    kLive = 0,         // the engine's registry or update list names this address: usable
    kUnasked = 1,      // off the main thread, every check that can run there passed: usable
    kNoObject = 2,     // not a readable object with a game vtable
    kRetired = 3,      // withdrawn by the mod's registry
    kNoWorld = 4,      // no GameWorld to ask
    kNoHandle = 5,     // no CHARACTER handle in the object
    kDoomed = 6,       // destroy accepted, waiting on the kill list
    kGone = 7,         // the handle resolves to nothing and the engine does not update this address
    kOtherObject = 8,  // the handle resolves to another character
    kNotStored = 9,    // the handle differs from the one the registry stored for this address: another character lives here
    kVerdicts = 10
};
inline bool Usable(int v) { return v == kLive || v == kUnasked; }
// The stored handle against the one read now: the serial decides; a registry row that stored no handle (0, 0) does not.
inline bool SameStored(unsigned int storedIndex, unsigned int storedSerial, unsigned int nowIndex, unsigned int nowSerial)
{
    (void)nowIndex;
    if (storedIndex == 0 && storedSerial == 0) return true;
    return storedSerial == nowSerial;
}
// After a live answer: the stored handle is brought up to date when its serial matches and its index moved.
inline bool Renote(unsigned int storedIndex, unsigned int storedSerial, unsigned int nowIndex, unsigned int nowSerial)
{
    if (storedIndex == 0 && storedSerial == 0) return false;
    return storedSerial == nowSerial && storedIndex != nowIndex;
}
inline int Judge(bool plausible, bool retired, bool worldUp, bool gotHandle, bool storedSame, bool doomed, bool onMain,
                 bool resolvedSelf, bool resolvedOther, bool inUpdateList)
{
    if (!plausible) return kNoObject;
    if (retired) return kRetired;
    if (!worldUp) return kNoWorld;
    if (!gotHandle) return kNoHandle;
    if (!storedSame) return kNotStored;
    if (doomed) return kDoomed;
    if (!onMain) return kUnasked;
    if (resolvedSelf) return kLive;
    if (inUpdateList) return kLive;
    if (resolvedOther) return kOtherObject;
    return kGone;
}
// A noted destroy ends on the EVENT, not on a clock: the main thread's per-frame sweep drops an entry once its handle no
// longer resolves to its address AND the address is not in the engine's update list. From then on LiveCharacter's own
// registry questions refuse that address anyway, so the entry has nothing left to add; while either still names it, it stays.
inline bool DoomEnds(bool resolvesToSelf, bool inUpdateList)
{
    return !resolvesToSelf && !inUpdateList;
}
// The engine is about to destroy the object at an address the registry holds a row for. The address alone names the row, not
// the character: a dead row keeps its address (a character that streamed out comes back under its uid), and the engine hands a
// freed address to any later object. The object's own CHARACTER handle, read while it is whole, against the handle the row
// stored at registration decides, by serial as SameStored does:
//   kDestroyIsRow   - the same serial: the row's character. Also a LIVE row that stored no handle when the object reads as a
//                     character: nothing to compare, and a live row names an address nothing has reported gone.
//   kDestroyNotRow  - another serial, or the object has no CHARACTER handle (a live row that stored none included): another
//                     object lives at this address. The row can never be its character again and the destroy is not ours.
//   kDestroyNoProof - a DEAD row that stored no handle: it was withdrawn because its handle stopped resolving, so the address
//                     may hold anything by now and nothing proves this object is the row's character. Not ours.
enum DestroyIdentity { kDestroyIsRow = 0, kDestroyNotRow = 1, kDestroyNoProof = 2 };
inline int DestroyIdentityOf(bool rowDead, unsigned int rowIndex, unsigned int rowSerial, bool objRead, unsigned int objIndex,
                             unsigned int objSerial)
{
    if (rowIndex == 0 && rowSerial == 0) return rowDead ? kDestroyNoProof : (objRead ? kDestroyIsRow : kDestroyNotRow);
    if (!objRead) return kDestroyNotRow;
    return SameStored(rowIndex, rowSerial, objIndex, objSerial) ? kDestroyIsRow : kDestroyNotRow;
}
inline bool DestroyAnswersUid(int v) { return v == kDestroyIsRow; }   // the row's uid is the answer (drop, announce)
inline bool DestroyMarksRow(int v)   { return v == kDestroyNotRow; }  // another object owns the address: the row is finished
// A row whose stored handle is not the one the object carries now (kNotStored) names either a DIFFERENT character built at a
// reused address, or the same character the engine gave a new handle (a new serial, often a new index and container; sometimes
// a whole squad at once). The character carries no uid, so the main thread asks more witnesses (spawn.cpp RehandleVerdict):
//   fingerprint      - the character's template record and two objects the character owns (its AnimationClass and its AI),
//                      stored on the row at registration and refreshed while the engine names the stored handle at the
//                      address (FingerprintOf). A character built later at a reused address has objects of its own, so two
//                      characters of one template (squad-mates share template and faction) are told apart; the faction is
//                      not a witness, because a hire or a squad move changes it. A row that stored none, or any witness
//                      unread now, is unknown;
//   doomed           - a destroy is noted for this address under the NEW or the STORED handle;
//   newResolvesSelf  - the engine's registry resolves the NEW handle to this very address;
//   newResolvesOther - it resolves the new handle to another character;
//   inActiveList     - the address is in the engine's active-character set.
// kRehandleRenote only when every witness says the same character (the row takes the new handle); kRehandleRefuse when one
// proves another (the fingerprint differs, the row is destroyed, the new handle names another object); otherwise undecided -
// nothing changes and the next check asks again.
enum Fingerprint { kFpUnknown = 0, kFpSame = 1, kFpDiffers = 2 };
const int kFpWitnesses = 3;   // the template record, the AnimationClass, the AI object
// Same only when every stored witness is known and equal to the one read now; any witness stored or read as 0, or a failed read,
// is unknown; otherwise differs.
inline int FingerprintOf(const void* const* stored, bool readNow, const void* const* now, int n)
{
    for (int k = 0; k < n; ++k)
        if (stored[k] == 0) return kFpUnknown;
    if (!readNow) return kFpUnknown;
    for (int k = 0; k < n; ++k)
        if (now[k] == 0) return kFpUnknown;
    for (int k = 0; k < n; ++k)
        if (stored[k] != now[k]) return kFpDiffers;
    return kFpSame;
}
enum Rehandle { kRehandleUndecided = 0, kRehandleRenote = 1, kRehandleRefuse = 2 };
inline int NotStoredJudge(bool rowDead, bool destroyed, bool doomed, bool newResolvesSelf, bool newResolvesOther, bool inActiveList,
                          int fingerprint)
{
    if (destroyed || newResolvesOther || fingerprint == kFpDiffers) return kRehandleRefuse;
    if (!rowDead && !doomed && newResolvesSelf && inActiveList && fingerprint == kFpSame) return kRehandleRenote;
    return kRehandleUndecided;
}
inline const char* RehandleName(int j)
{
    return j == kRehandleRenote ? "renote" : j == kRehandleRefuse ? "refuse" : j == kRehandleUndecided ? "undecided" : "?";
}
inline const char* FingerprintName(int f)
{
    return f == kFpSame ? "same" : f == kFpDiffers ? "differs" : f == kFpUnknown ? "unknown" : "?";
}
// The mod's table holds a row of THIS game's own person (his uid, his handle, his fingerprint) at an address, and a body stands there
// now. The engine hands the memory of a removed person to the next one it makes, so the address alone never says who the body is:
//   rowAway         - the row is withdrawn (its handle stopped resolving) and the adoption sweep meets the body; otherwise the row still
//                     stands and the liveness check read another handle on the body;
//   own / player    - this game runs the row's uid / the uid or the body is a player's character: only an own person who is no player's
//                     is ever judged. Another game's copy keeps its own road (NotStoredJudge, then a fresh copy asked of its owner);
//   bodyRead        - the body's CHARACTER handle was read;
//   stored          - the row stored a handle. None stored proves nothing;
//   sameSerial      - the body's serial is the stored one;
//   fingerprint     - FingerprintOf, the row's witnesses against the body's;
//   newResolvesSelf - the engine's registry resolves the body's handle to this address.
// kReusedKeep: the row is kept as it is (the person came back, has a new handle, or nothing says otherwise). kReusedNew: another person -
// the row's uid is finished and the body gets an id of its own. kReusedAskLater: the body does not read yet - asked again at the next
// sweep. A withdrawn row must be proven (the serial or the fingerprint); a standing one is kept unless it is disproven.
enum ReusedRow { kReusedKeep = 0, kReusedNew = 1, kReusedAskLater = 2 };
inline int ReusedRowJudge(bool rowAway, bool own, bool player, bool bodyRead, bool stored, bool sameSerial, int fingerprint, bool newResolvesSelf)
{
    if (!own || player) return kReusedKeep;
    if (!bodyRead) return rowAway ? kReusedAskLater : kReusedKeep;
    if ((stored && sameSerial) || fingerprint == kFpSame) return kReusedKeep;
    if (rowAway) return kReusedNew;
    return (stored && fingerprint == kFpDiffers && newResolvesSelf) ? kReusedNew : kReusedKeep;
}
// THE SQUAD'S RECORD WHEN THE NEW PERSON HAS AN ID OF ITS OWN (kReusedNew): a record written while the old row stood lists the old uid under
// the new body's own handle, and its stored part is that body's. Left there beside the new uid it is one person under two uids, which no
// game lays (personrec.h kAsmDoubled). listedForBody - the uid the record of the squad the body stands in lists for exactly the body's
// handle (uidkeep::Find; 0 none); oldLives - oldUid has another body in this game. true = oldUid goes on that squad's gone list. An entry
// under another handle, or in another squad's record, is a person who may only sleep: it stays.
inline bool ReusedTellsGone(unsigned int listedForBody, unsigned int oldUid, unsigned int newUid, bool oldLives)
{
    return oldUid != 0 && newUid != 0 && newUid != oldUid && listedForBody == oldUid && !oldLives;
}
// The names the REPORT line prints, in Verdict order.
inline const char* VerdictName(int v)
{
    static const char* const k[kVerdicts] = { "live", "unasked", "noObject", "retired", "noWorld", "noHandle", "doomed", "gone", "otherObject", "notStored" };
    return (v >= 0 && v < kVerdicts) ? k[v] : "?";
}
}
#endif
