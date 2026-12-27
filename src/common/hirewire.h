/* src/common/hirewire.h - recruit1 R0 (docs/design-recruit1.md 4). MSG_HIRE (55, reliable): hiring a recruit the OTHER game
 * runs. The hirer asks (REQ), the owner answers once (OK / NO) after its live check, the hirer takes the person and hires it,
 * then says what happened (DONE). An owner's own local hire also sends DONE {taken 0, joined 1} so the other game re-files
 * its copy.
 *
 *   kind u8 (1 REQ, 2 OK, 3 NO, 4 DONE) | reqId u32 | uid u32 | hirerUid u32 | price i32 | joinType u8 (3, 18, 42 or 48)
 *   | reason u8 | taken u8 (0/1) | joined u8 (0/1) | len u8 (<= 64) + the person's faction name as the hirer saw it
 *   | gen u32 | [giveId u32 - T-1135: only on a given character's DONE, never 0 when present]
 *
 * Pure: no engine memory, no Windows; the offline suite hits the same bytes. C++03 (VS2010 v100).
 */
#pragma once

#include <cstring>
#include <string>
#include <vector>

namespace coophire {

const int kHireReq  = 1;
const int kHireOk   = 2;
const int kHireNo   = 3;
const int kHireDone = 4;

/* NO reasons (the owner's live check, design 1 step 4) */
const int kNoNone     = 0;
const int kNoNotMine  = 1;   /* the uid is not run by the answering game */
const int kNoGone     = 2;   /* no plausible character for the uid */
const int kNoDowned   = 3;   /* dead, knocked out or otherwise down */
const int kNoFaction  = 4;   /* already in a player / peer faction, or not the faction the hirer saw */
const int kNoCombat   = 5;   /* in combat mode */
const int kNoReserved = 6;   /* already promised to an earlier request */
const int kNoCaged    = 7;   /* the cage / prison mode field (Character+0x2F8 inSomething) cannot be read; a caged person is not refused:
                                 the game's own lines recruit some people through the bars */
const int kNoSlave    = 8;   /* the slave state cannot be read (slave1's reader); a slave is not refused: a freed slave joins its freer */
const int kNoBlocked  = 9;   /* reserved: the owner could not write (never sent in R0-a - it holds instead) */
const int kNoReasonMax = 9;

const size_t kHireFixedSize = 1 + 4 + 4 + 4 + 4 + 1 + 1 + 1 + 1 + 1;   /* 22 */
const size_t kHireNameMax = 64;
const size_t kHireGenSize = 4;   /* M7a A1 build 1 [a1b1-hw4]: the trailing u32 gen */
const size_t kHireGiveSize = 4;  /* T-1135: the u32 offer id after the gen, present only when it is not 0 */

const int kHireDecodeOk        = 0;
const int kHireDecodeTooShort  = 1;
const int kHireDecodeBadKind   = 2;
const int kHireDecodeBadField  = 3;   /* joinType not 3/18/42/48, reason above max, taken/joined above 1 */
const int kHireDecodeBadLength = 4;   /* name length over the max, or past the end */

struct HireMsg
{
    int          kind;
    unsigned int reqId;
    unsigned int uid;
    unsigned int hirerUid;
    int          price;
    int          joinType;
    int          reason;
    int          taken;
    int          joined;
    std::string  faction;
    unsigned int gen;   /* M7a A1 build 1 [a1b1-hw0] (protocol 118): OK - the owner's generation for uid; DONE taken=1 - the hirer's (it holds max(OK's, its copy record) + 1); a give's DONE taken=0 for a character handed back - the gen the receiver released it at (T-1135 review fold 1); else 0 */
    unsigned int giveId;   /* T-1135 (protocol 191): DONE of a character given by its player - the offer id (src/common/givewire.h); else 0 */
    HireMsg() : kind(0), reqId(0), uid(0), hirerUid(0), price(0), joinType(18), reason(0), taken(0), joined(0), gen(0), giveId(0) {}
};

inline bool HireFieldsValid(const HireMsg& m)
{
    if (m.kind < kHireReq || m.kind > kHireDone) return false;
    /* 3 / 18: a dialogue hire; 42 / 48 (T-478 step 6, protocol 209): a slave / animal bought in the buyer's own buying window -
       the owner reserves the character, the buyer takes it and runs the engine's own confirm (hire.cpp BuyConfirm) */
    if (m.joinType != 3 && m.joinType != 18 && m.joinType != 42 && m.joinType != 48) return false;
    if (m.reason < 0 || m.reason > kNoReasonMax) return false;
    if (m.taken < 0 || m.taken > 1 || m.joined < 0 || m.joined > 1) return false;
    return m.faction.size() <= kHireNameMax;
}

/* false (nothing appended) when a field is out of range. */
inline bool EncodeHire(std::vector<char>* b, const HireMsg& m)
{
    if (b == 0 || !HireFieldsValid(m)) return false;
    const size_t at = b->size();
    b->resize(at + kHireFixedSize + m.faction.size() + kHireGenSize + (m.giveId != 0 ? kHireGiveSize : 0));   /* [a1b1-hw1]: + the u32 gen tail; T-1135: + the offer id when there is one */
    char* p = &(*b)[at];
    p[0] = (char)(unsigned char)m.kind;
    std::memcpy(p + 1, &m.reqId, 4);
    std::memcpy(p + 5, &m.uid, 4);
    std::memcpy(p + 9, &m.hirerUid, 4);
    std::memcpy(p + 13, &m.price, 4);
    p[17] = (char)(unsigned char)m.joinType;
    p[18] = (char)(unsigned char)m.reason;
    p[19] = (char)(unsigned char)m.taken;
    p[20] = (char)(unsigned char)m.joined;
    p[21] = (char)(unsigned char)m.faction.size();
    if (!m.faction.empty()) std::memcpy(p + kHireFixedSize, m.faction.data(), m.faction.size());
    std::memcpy(p + kHireFixedSize + m.faction.size(), &m.gen, 4);   /* [a1b1-hw2] */
    if (m.giveId != 0) std::memcpy(p + kHireFixedSize + m.faction.size() + kHireGenSize, &m.giveId, 4);   /* T-1135 */
    return true;
}

/* WHERE A DONE GOES. A DONE that moved the person (taken: the hirer runs it now) or put it in a player's faction (joined) goes to EVERY
   game: the owner releases it, and every other game moves its copy into the hirer's faction (hire.cpp Finish is the only place a copy's
   faction follows a hire - the owner-moved word carries the owner, not the faction). A DONE that moved nothing (an abandoned take, a
   late OK) only clears the owner's promise and goes back to the asker alone. 1 = every game. */
inline int HireDoneToEveryGame(int taken, int joined)
{
    return (taken != 0 || joined != 0) ? 1 : 0;
}

/* WHOSE SQUAD A RECRUIT'S COPY JOINS. The squad of the hirer's own copy, only while that copy is in the faction the recruit's copy is
   put in; 0 = no squad named, the engine makes one of that faction. The hirer named can be a fellow recruit whose own DONE is still on
   its way: his copy stands in his old faction's squad, and a person in a squad of another faction crashes the engine when his cage's
   area unloads (it takes the sleeping squad off the person's faction's list, not off its own). */
inline int HireJoinsHirerSquad(int hirerCopyHere, int hirerCopyInTargetFaction)
{
    return (hirerCopyHere != 0 && hirerCopyInTargetFaction != 0) ? 1 : 0;
}

/* Nothing is written on a refusal. */
inline int DecodeHire(const char* p, size_t size, HireMsg* out)
{
    if (p == 0 || out == 0 || size < kHireFixedSize) return kHireDecodeTooShort;
    HireMsg m;
    m.kind = (int)(unsigned char)p[0];
    if (m.kind < kHireReq || m.kind > kHireDone) return kHireDecodeBadKind;
    std::memcpy(&m.reqId, p + 1, 4);
    std::memcpy(&m.uid, p + 5, 4);
    std::memcpy(&m.hirerUid, p + 9, 4);
    std::memcpy(&m.price, p + 13, 4);
    m.joinType = (int)(unsigned char)p[17];
    m.reason = (int)(unsigned char)p[18];
    m.taken = (int)(unsigned char)p[19];
    m.joined = (int)(unsigned char)p[20];
    const size_t len = (size_t)(unsigned char)p[21];
    const size_t base = kHireFixedSize + len + kHireGenSize;
    if (len > kHireNameMax || (base != size && base + kHireGiveSize != size)) return kHireDecodeBadLength;   /* [a1b1-hw3]: exactly the name and the gen tail; T-1135: and the offer id when present */
    m.faction.assign(p + kHireFixedSize, len);
    std::memcpy(&m.gen, p + kHireFixedSize + len, 4);
    if (base + kHireGiveSize == size) { std::memcpy(&m.giveId, p + base, 4); if (m.giveId == 0) return kHireDecodeBadField; }   /* T-1135: a present offer id is never 0 */
    if (!HireFieldsValid(m)) return kHireDecodeBadField;
    *out = m;
    return kHireDecodeOk;
}

} // namespace coophire
