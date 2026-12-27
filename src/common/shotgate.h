/* src/common/shotgate.h - who fires a copy's bolts and which game decides a bolt's hit (game-to-game protocol 186).
 *
 * WHO FIRES. A copy (a character another game runs) fires when, and only when, the game that runs it says its engine fired:
 * each MSG_SHOT_FIRED (one per real fire there) makes this game fire the copy's real bolt through the engine's own fire
 * routine (GunClass::shoot 0x43A390), on the main thread at the K2 safe point, aimed where the owner aimed (AimHere). The
 * copy's own engine fires (the per-frame ranged update 0x43AB40) are always held (Shoot): the fire routine does not run - no
 * bolt, no sound, the gun keeps its bolt - and the update goes on as after a fire. This game's own characters and characters
 * with no replicated uid are never held. An arrived fire waits up to kFireWaitMs for its copy to be ready (the copy exists, its
 * ranged mode is on and it holds a gun - FireWaitOver); past that it is dropped, counted.
 *
 * THE LAUNCH SPOT. A gun keeps its own idea of where it is, and only its engine's per-frame ranged update, which a copy does
 * not run, brings it up to date: before a copy's fire the plugin asks the gun for it, and the bolt leaves only from a spot
 * near the shooter (LaunchNear). A far spot is a gun that was never told, or a drawn crossbow whose place the renderer has not
 * set yet (a body off screen): the engine then gives the character's position twice over. The bolt then leaves as the engine
 * fires a gun that has no model: from 10 above the shooter's position (kLaunchBare).
 *
 * TURRETS. A turret's gunner holds no gun: the turret has it, and a copy does not know which turret it mans. So the fire names
 * the turret (Turret below: its position key, and the key of the building it stands in or on), and the victim's game fires its
 * own turret of that name, with the copy as the shooter. It is ready when its gun is there, the gun's model is built and the
 * bolt's material came with the model (TurretReady). A turret's bolt flies where its barrel points, whatever aim point the fire
 * is given, so the barrel's turn is set for that fire from the muzzle to the aim point (TurretTurn). The launch spot is checked
 * against the turret's place, never the gunner's, and there is no 10-above spot. When the gunner's aim ray struck the very thing
 * the turret stands on, the engine starts his bolt kTurretAhead in front of the barrel's joint, past it; only a gunner's aim makes
 * that ray, so the fire says it (Turret::ahead) and the victim's game starts its bolt there too. A turret that is another one here
 * (upgraded on one game only), or two that answer to the name, fires nothing.
 *
 * WHOSE BOLT. A bolt belongs to the game whose shooter fired it, to its end: the shooter, the victim or both can pass to another
 * game while it flies, and the shooter's copy can be taken away. So each fire is kept (BoltFired: whose shooter, a copy's or our
 * own, and the target's uid), tied to the engine's bolt object at that object's first step (BoltBegins) and asked for at its hit
 * (BoltAt). A hit is judged by that, never by who runs the shooter by then: the shooter's game and the game that fired the same
 * bolt again with the copy would else both decide it, or neither. The memory ends with the bolt (BoltEnds), with the next bolt
 * in the same object, and with the world. A bolt with no memory (nobody's bolt, or its step hook is not in) is judged by who
 * runs the shooter now.
 *
 * A SHOT AT ANOTHER GAME'S PLAYER CHARACTER IS DECIDED WHOLE BY THE GAME THAT RUNS HIM. The shooter's game fires its bolt, sees that
 * the target is another game's player character and says so on the fire (kTailWhole); that word, never a game's own idea of the target,
 * settles it on every game, so no two games can decide one shot (WholeAt):
 *   - the shooter's game (kWholeElsewhere, its own bolt): the bolt wounds nobody and sends nothing. On a copy the engine's hit runs for
 *     the look only (kHitLeave); on somebody this game runs there is no hit at all (kHitElsewhere): his wound comes by MSG_SHOT, if any;
 *   - the target's game (kWholeHere, the copy's bolt): whoever the engine lets that bolt strike is struck - the target, or whoever stands
 *     in its way: whom that game knows for an enemy of the shooter always, anybody else but for a chance from the shooter's skill. Somebody this game runs is
 *     wounded here (kHitHere); somebody another game runs is wounded by that game, told by MSG_SHOT (kHitSendOn);
 *   - any other game (kWholeElsewhere, a copy's bolt): the look only.
 * One bolt ends at the first one it strikes, so a shot wounds one or nobody. Nobody is wounded when the target's game does not fire it:
 * the target or the shooter's copy is not there, the turret is not found, or that game has left. A target who is down or dead there is
 * aimed at where he lies.
 *
 * WHOSE MSG_SHOT IS TAKEN. That of the game that runs the shooter, or ran him at a fire (Firers), as for a shot at an NPC. And that
 * of a game which decided a whole shot: only for a shot this game knows by the shooter's game's own word - its MSG_SHOT_FIRED heard
 * here, or this game's own fire (Shots: the shooter, and who ran the target then) - once for each such shot, at most kFirerMs later. A
 * game's word that it shot at its own character makes no such shot. So nobody can wound others without having been shot at, nor oftener.
 *
 * AIMED BOLTS. Any other copy's bolt that strikes our own player character runs the engine's hit here only when that very bolt was
 * fired at him. A bolt its owner fired at no replicated character (target 0), or at another character, is for the look only
 * here: the owner's game never aimed it at our character (its range and aim tests never approved a shot at it) and shows no
 * hit on it either, so a hit here would be one nobody fired.
 *
 * WHO DECIDES A HIT (HitDecideBolt, asked inside the engine's bolt hit Character::iShotYou 0x4398F0 on the game where it runs), for
 * every shot that is not decided whole by the target's game:
 *   - a bolt on a PLAYER character (or player-faction person) is decided by that character's owner's game, with the copy's
 *     bolt there: the copy's aimed bolt on our own player character runs the engine's hit here (kHitHere; not aimed at it:
 *     kHitBlockNotAimed); our bolt on the copy of another game's player character runs the engine's hit on the copy for the
 *     look only (the copy's damage is skipped there) and nothing is sent (kHitLeave);
 *   - a bolt on an NPC is decided by the shooter's game: our bolt on the copy of another game's NPC runs here and MSG_SHOT
 *     carries the hit to the NPC's game (kHitSend); a copy's bolt on our NPC makes no hit here (kHitBlock);
 *   - a victim not classified yet keeps the shooter's game deciding (kHitSend on the shooter's game; on the victim's game the
 *     copy's bolt is blocked, kHitBlockUnclassified). Each game classifies on its own sweep, so for up to one sweep the two
 *     games can answer differently for one bolt and the hit can land on neither; both sides count it (SentUnclassified on the
 *     shooter's game, kHitBlockUnclassified on the victim's), as melee counts meleeKeptUnclassified;
 *   - our bolt on our own character or on a character with no uid, and a bolt of a character with no uid: the engine's hit
 *     runs as it is (kHitRun).
 * ShotReceiverApplies: the victim's game takes the MSG_SHOT of the shooter's game only for a victim it does not classify as a player
 * character - for a player character the copy's bolt here decides, and the message would count the hit twice. That of a game which
 * decided the whole shot is taken for a player character too: no bolt here decides that shot.
 *
 * MSG_SHOT_FIRED (82, RELIABLE, the shooter's game -> every game in the shooter's area, on the character stream's road):
 *   shooterUid u32 | targetUid u32 (0 = no replicated character) | aim x,y,z f32 (the owner's engine's aim point for that
 *   fire) | targetAt x,y,z f32 (the target's position on the owner's game; 0,0,0 for target 0), little-endian, 32 bytes.
 *   A shot the target's game decides whole goes on: kTailWhole u8.
 *   A turret's fire goes on: kTailTurret u8 | n u8 | n bytes, the turret's position key | m u8 | m bytes, the key of the building
 *   it stands in or on (m 0: none) | flags u8, bit 0 the bolt starts ahead of the joint (Turret::ahead). A tail that ends before the
 *   flags has none set; bytes after them are ignored; a tail that is cut or bad names no turret, and the fire itself still stands.
 *
 * Pure: no engine memory, no Windows, no allocation; the plugin holds one Store and one Bolts under a lock (Firers and Shots are the
 * main thread's) and the offline suite runs the
 * same functions. Times are millisecond ticks (GetTickCount in the plugin); differences are unsigned, so a wrap is harmless.
 * C++03 (VS2010 v100).
 */
#pragma once

#include <cmath>
#include <cstring>
#include <vector>

namespace shotgate {

const unsigned int kFireWaitMs = 1000;   /* how long an arrived fire waits for its copy to be ready */
const int          kSlots      = 64;     /* copies tracked at once */
const int          kLogPerCopy = 3;      /* hold lines per copy (the plugin's [SHOTGATE] line) */
const size_t       kWireSize   = 32;     /* MSG_SHOT_FIRED */
const float        kAimMax     = 1.0e7f; /* a coordinate's bound on the wire */
const float        kLaunchNearMax = 60.0f;  /* a launch spot's distance from its shooter, 10 units a metre: muzzles stand 10 to 25
                                               away, a turret's a little more, a spot that is wrong thousands */
const int          kBoltFires  = 64;     /* fires whose bolt has not made its first step yet: a frame's worth */
const int          kBolts      = 128;    /* bolts in flight */
const int          kFirers     = 64;     /* shooters of other games that fired lately */
const int          kShots      = 128;    /* shots at another game's player character known here, not yet used up */
const unsigned int kFirerMs    = 30000;  /* how long after a fire its hit may arrive; the longest flight is about 13 s */
const int          kHandNums   = 5;      /* the numbers of an engine handle */
const int          kTurretKeyMax = 63;   /* a position key's characters in the message */
const unsigned int kTurretLookMs = 100;  /* between two looks for a turret that was not found, whoever fires it.. */
const unsigned int kTurretSlowMs = 1000; /* ..and once it was missed for half a fire's wait */
const float        kTurretMinAim = 1.0f; /* the aim point is at least this far in front of the muzzle */
const float        kTurretAhead  = 50.0f;   /* the engine's own number: where a bolt starts that would strike what its turret stands on */

/* Who a fire belongs to: shooterMine 1 this game runs it, 0 a copy (uid != 0). Only kGated is ever held. */
enum { kNotCopy = 0, kOwn = 1, kGated = 2 };

inline int RuleFor(unsigned int uid, int mine)
{
    if (uid == 0) return kNotCopy;
    if (mine) return kOwn;
    return kGated;
}

struct Counts
{
    long long held;             /* copy fires of the copy's own engine, held */
    long long holds;            /* runs of holds (a run ends when the copy fires on its owner's word) */
    long long aimed;            /* copies' bolts fired here at one of our player characters */
    long long hitAimed;         /* a copy's bolt struck the one it was fired at here: the hit runs here */
    long long hitNamed;         /* of hitAimed: a bolt with no memory, the engine itself named him */
    long long notAimed;         /* a copy's bolt struck our player character it was not aimed at: the look only */
    long long passOwn, passNotCopy;
    long long wholeOther;       /* a whole shot decided here struck another one than its target, run here (or with no uid): the hit runs here */
    long long wholeOn;          /* ..struck somebody another game runs: that game is told */
    long long wholeBlocked;     /* our own bolt of a shot decided elsewhere struck somebody this game runs: no hit */
};

struct Slot
{
    unsigned int uid;           /* 0 = free */
    unsigned int touched;       /* last fire / hold, for reuse of a slot */
    int          holding;       /* 1 while its own fires are being held */
    int          holdRuns;
    int          logged;        /* hold runs already given a log line */
};

struct Store
{
    Slot   s[kSlots];
    Counts c;
};

inline void Reset(Store* st) { std::memset(st, 0, sizeof(*st)); }

/* The slot of uid, or 0. */
inline Slot* Find(Store* st, unsigned int uid)
{
    if (uid == 0) return 0;
    for (int i = 0; i < kSlots; ++i)
        if (st->s[i].uid == uid) return &st->s[i];
    return 0;
}

/* The slot of uid, or one taken for it: an empty slot first, else the least recently used. */
inline Slot* FindOrMake(Store* st, unsigned int uid, unsigned int now)
{
    Slot* freeSlot = 0;
    Slot* reuse = 0;
    for (int i = 0; i < kSlots; ++i)
    {
        Slot* s = &st->s[i];
        if (s->uid == uid) return s;
        if (s->uid == 0) { if (freeSlot == 0) freeSlot = s; continue; }
        if (reuse == 0 || (unsigned int)(now - s->touched) > (unsigned int)(now - reuse->touched)) reuse = s;
    }
    Slot* s = (freeSlot != 0) ? freeSlot : reuse;
    std::memset(s, 0, sizeof(*s));
    s->uid = uid;
    s->touched = now;
    return s;
}

/* The copy uid fired one bolt here at one of our player characters, on its owner's word: its run of held own fires ends. */
inline void FiredHere(Store* st, unsigned int uid)
{
    Slot* s = Find(st, uid);
    if (s != 0) s->holding = 0;
    if (uid != 0) ++st->c.aimed;
}

/* The engine's fire routine for uid's character, from that character's own engine (the per-frame ranged update). mine: this
   game runs the shooter. Returns 1 when the fire runs, 0 when it is held (every fire of a copy). */
inline int Shoot(Store* st, unsigned int uid, int mine, unsigned int now)
{
    switch (RuleFor(uid, mine))
    {
    case kOwn:    ++st->c.passOwn; return 1;
    case kGated:  break;
    default:      ++st->c.passNotCopy; return 1;
    }
    ++st->c.held;
    Slot* s = FindOrMake(st, uid, now);
    s->touched = now;
    if (!s->holding) { s->holding = 1; ++s->holdRuns; ++st->c.holds; }
    return 0;
}

/* Hold runs not yet logged, at most kLogPerCopy per copy and `max` in all: fills uids / runs, marks them logged. */
inline int TakeLogs(Store* st, unsigned int* uids, int* runs, int max)
{
    int n = 0;
    for (int i = 0; i < kSlots && n < max; ++i)
    {
        Slot* s = &st->s[i];
        if (s->uid == 0 || s->logged >= kLogPerCopy || s->holdRuns <= s->logged) continue;
        ++s->logged;
        uids[n] = s->uid;
        runs[n] = s->holdRuns;
        ++n;
    }
    return n;
}

/* ---- which game decides one bolt's hit ----
   shooterMine / victimMine: 1 this game runs it, 0 a copy, -1 no replicated uid; victimPlayer: 1 a player character or
   player-faction person, 0 an NPC, -1 not classified (or no uid). */
enum { kHitRun = 0, kHitSend = 1, kHitLeave = 2, kHitHere = 3, kHitBlock = 4, kHitBlockUnclassified = 5, kHitBlockNotAimed = 6,
       kHitElsewhere = 7, kHitSendOn = 8 };

inline int HitDecide(int shooterMine, int victimMine, int victimPlayer)
{
    if (shooterMine == 0)
    {
        if (victimMine == 1 && victimPlayer == 1) return kHitHere;
        if (victimMine == 1 && victimPlayer == -1) return kHitBlockUnclassified;
        return kHitBlock;
    }
    if (shooterMine == 1 && victimMine == 0) return (victimPlayer == 1) ? kHitLeave : kHitSend;
    return kHitRun;
}

/* ---- a shot decided whole by the target's game ---- */
enum { kWholeNo = 0, kWholeHere = 1, kWholeElsewhere = 2 };   /* no such shot; this game decides it; another game does */

/* The shooter's game, at its own fire: does the target's game decide this shot? targetMine / targetPlayer as HitDecide's. */
inline int WholeAsk(int targetMine, int targetPlayer) { return (targetMine == 0 && targetPlayer == 1) ? 1 : 0; }

/* What an arrived fire is here. said: the shooter's game's word on it; targetMine: 1 this game runs the target. */
inline int WholeAt(int said, int targetMine)
{
    if (!said) return kWholeNo;
    return targetMine == 1 ? kWholeHere : kWholeElsewhere;
}

/* ---- whose bolt it is ---- */
struct BoltFire                 /* a fire whose bolt has not made its first step */
{
    unsigned int seq;           /* 0 = free; the lowest is the oldest */
    unsigned int uid;           /* the shooter */
    int          copy;          /* 1 a copy fired it here on its owner's word, 0 our own shooter */
    unsigned int target;        /* whom it was fired at, 0 no replicated character */
    int          whole;         /* kWhole* */
    int          no;            /* the fire's number in this game's log lines, 0 none */
    int          shooter[kHandNums];
    int          at[kHandNums]; /* the target's handle; only with hasAt */
    int          hasAt;
};
struct Bolt                     /* a bolt in flight, by its engine object */
{
    const void*  h;             /* 0 = free */
    unsigned int seq;
    unsigned int uid;
    int          copy;
    unsigned int target;
    int          whole;
    int          no;
    int          ended;         /* 1 it struck a character: kept for that hit, the object may be used again after it */
};
struct Bolts
{
    BoltFire     fire[kBoltFires];
    Bolt         bolt[kBolts];
    unsigned int seq;
    long long    begun;         /* bolts tied to their fire */
    long long    lost;          /* fires or bolts dropped because the table was full */
};

inline void BoltsForget(Bolts* b)
{
    std::memset(b->fire, 0, sizeof(b->fire));
    std::memset(b->bolt, 0, sizeof(b->bolt));
}

inline bool HandSame(const int* a, const int* b)
{
    for (int i = 0; i < kHandNums; ++i) if (a[i] != b[i]) return false;
    return true;
}

/* Right before the engine's fire routine makes a bolt for uid's character. targetHand 0: fired at nobody. whole, no: BoltFire's. */
inline void BoltFired(Bolts* b, unsigned int uid, int copy, unsigned int target, const int* shooterHand, const int* targetHand,
                      int whole = kWholeNo, int no = 0)
{
    if (uid == 0) return;
    BoltFire* f = &b->fire[0];
    for (int i = 1; i < kBoltFires && f->seq != 0; ++i)
        if (b->fire[i].seq < f->seq) f = &b->fire[i];
    if (f->seq != 0) ++b->lost;
    std::memset(f, 0, sizeof(*f));
    f->seq = ++b->seq;
    f->uid = uid;
    f->copy = copy;
    f->target = target;
    f->whole = whole;
    f->no = no;
    f->hasAt = (targetHand != 0) ? 1 : 0;
    for (int i = 0; i < kHandNums; ++i)
    {
        f->shooter[i] = shooterHand[i];
        if (targetHand != 0) f->at[i] = targetHand[i];
    }
}

/* The fire routine failed for uid's character: its newest waiting fire has no bolt. */
inline void BoltUnfired(Bolts* b, unsigned int uid)
{
    BoltFire* f = 0;
    for (int i = 0; i < kBoltFires; ++i)
        if (b->fire[i].seq != 0 && b->fire[i].uid == uid && (f == 0 || b->fire[i].seq > f->seq)) f = &b->fire[i];
    if (f != 0) f->seq = 0;
}

inline Bolt* BoltFind(Bolts* b, const void* h)
{
    for (int i = 0; i < kBolts; ++i) if (h != 0 && b->bolt[i].h == h) return &b->bolt[i];
    return 0;
}

/* The bolt h has not flown yet (its age is 0): it is the bolt of the oldest waiting fire with its two handles. 1 tied. With no
   such fire it is a bolt already tied (its first step while the game stands still comes again), or nobody's in a used object. */
inline int BoltBegins(Bolts* b, const void* h, const int* shooterHand, const int* targetHand)
{
    BoltFire* f = 0;
    for (int i = 0; i < kBoltFires; ++i)
    {
        BoltFire* x = &b->fire[i];
        if (x->seq == 0 || (f != 0 && x->seq > f->seq) || !HandSame(x->shooter, shooterHand)) continue;
        if (x->hasAt && !HandSame(x->at, targetHand)) continue;
        f = x;
    }
    Bolt* r = BoltFind(b, h);
    if (f == 0)
    {
        if (r != 0 && r->ended) std::memset(r, 0, sizeof(*r));
        return 0;
    }
    if (r == 0)
    {
        r = &b->bolt[0];
        for (int i = 1; i < kBolts && r->h != 0; ++i)
        {
            Bolt* x = &b->bolt[i];
            if (x->h == 0 || (x->ended && !r->ended) || (x->ended == r->ended && x->seq < r->seq)) r = x;
        }
        if (r->h != 0 && !r->ended) ++b->lost;
    }
    r->h = h;
    r->seq = f->seq;
    r->uid = f->uid;
    r->copy = f->copy;
    r->target = f->target;
    r->whole = f->whole;
    r->no = f->no;
    r->ended = 0;
    f->seq = 0;
    ++b->begun;
    return 1;
}

/* The bolt h flies no longer. struck: it met a character, whose hit is still to be asked for. */
inline void BoltEnds(Bolts* b, const void* h, int struck)
{
    Bolt* r = BoltFind(b, h);
    if (r == 0) return;
    if (struck) r->ended = 1;
    else std::memset(r, 0, sizeof(*r));
}

/* Whose bolt h is: 1 and *out, or 0 not known. */
inline int BoltAt(Bolts* b, const void* h, Bolt* out)
{
    const Bolt* r = BoltFind(b, h);
    if (r == 0) return 0;
    *out = *r;
    return 1;
}

/* The hit of a bolt whose shot one game decides whole (b.whole is not kWholeNo). The shooter himself is never struck by his copy's
   bolt. */
inline int HitDecideWhole(Store* st, const Bolt& b, int victimMine, unsigned int victimUid)
{
    if (b.whole == kWholeElsewhere)
    {
        if (b.copy) return kHitBlock;
        if (victimMine == 0) return kHitLeave;
        ++st->c.wholeBlocked;
        return kHitElsewhere;
    }
    if (victimUid != 0 && victimUid == b.uid) return kHitBlock;
    if (victimMine == 0) { ++st->c.wholeOn; return kHitSendOn; }
    if (victimUid != 0 && victimUid == b.target) ++st->c.hitAimed;
    else ++st->c.wholeOther;
    return kHitHere;
}

/* HitDecide for one bolt, judged by whose shooter fired it (bolt; 0 = not known: by shooterMine, who runs him now); a shot decided
   whole by the target's game: HitDecideWhole. Any other copy's bolt
   on our player character runs here only when that bolt was fired at him, otherwise kHitBlockNotAimed. boltNames: the engine's
   own answer that the bolt's target is the one it struck, asked only for a bolt not known. */
inline int HitDecideBolt(Store* st, const Bolt* bolt, int shooterMine, int victimMine, unsigned int victimUid, int victimPlayer,
                         int boltNames)
{
    if (bolt != 0 && bolt->whole != kWholeNo) return HitDecideWhole(st, *bolt, victimMine, victimUid);
    const int how = HitDecide((bolt != 0) ? (bolt->copy ? 0 : 1) : shooterMine, victimMine, victimPlayer);
    if (how != kHitHere) return how;
    if (bolt != 0 ? (victimUid == 0 || bolt->target != victimUid) : !boltNames) { ++st->c.notAimed; return kHitBlockNotAimed; }
    ++st->c.hitAimed;
    if (bolt == 0) ++st->c.hitNamed;
    return how;
}

/* ---- the victim's game: who fired ---- */
struct Firers
{
    unsigned int uid[kFirers];  /* 0 = free */
    unsigned int peer[kFirers];
    unsigned int at[kFirers];
};

/* A MSG_SHOT_FIRED of the shooter uid came from the game that runs him. */
inline void NoteFirer(Firers* f, unsigned int uid, unsigned int peer, unsigned int now)
{
    if (uid == 0) return;
    int k = 0;
    for (int i = 0; i < kFirers; ++i)
    {
        if (f->uid[i] == uid && f->peer[i] == peer) { k = i; break; }
        if (f->uid[k] == 0) continue;
        if (f->uid[i] == 0 || (unsigned int)(now - f->at[i]) > (unsigned int)(now - f->at[k])) k = i;
    }
    f->uid[k] = uid; f->peer[k] = peer; f->at[k] = now;
}

/* Did that game run the shooter at a fire whose bolt can still be under way? Its MSG_SHOT is then the hit of its own bolt, also
   after the shooter passed to another game. */
inline bool FirerWas(const Firers* f, unsigned int uid, unsigned int peer, unsigned int now)
{
    for (int i = 0; i < kFirers; ++i)
        if (uid != 0 && f->uid[i] == uid && f->peer[i] == peer) return (unsigned int)(now - f->at[i]) < kFirerMs;
    return false;
}

/* ---- the victim's game: shots at another game's player character that game decides whole ---- */
struct Shots
{
    unsigned int uid[kShots];   /* the shooter, 0 = free */
    unsigned int peer[kShots];  /* who ran the target when the shot was heard of: that game decides it */
    unsigned int at[kShots];
};

/* One shot, by the shooter's game's word. A full list gives up its oldest. */
inline void NoteShot(Shots* s, unsigned int uid, unsigned int peer, unsigned int now)
{
    if (uid == 0) return;
    int k = 0;
    for (int i = 0; i < kShots; ++i)
    {
        if (s->uid[i] == 0) { k = i; break; }
        if ((unsigned int)(now - s->at[i]) > (unsigned int)(now - s->at[k])) k = i;
    }
    s->uid[k] = uid; s->peer[k] = peer; s->at[k] = now;
}

/* A MSG_SHOT of the shooter uid from the game `peer`: is it the hit of a shot that game decides? Such a shot is used up by it, the
   oldest first. same(a, b): are the two keys one player? */
template<class Same> inline bool TakeShot(Shots* s, unsigned int uid, unsigned int peer, unsigned int now, Same same)
{
    if (uid == 0) return false;
    int k = -1;
    for (int i = 0; i < kShots; ++i)
    {
        if (s->uid[i] != uid || (unsigned int)(now - s->at[i]) >= kFirerMs || !same(s->peer[i], peer)) continue;
        if (k < 0 || (unsigned int)(now - s->at[i]) > (unsigned int)(now - s->at[k])) k = i;
    }
    if (k < 0) return false;
    s->uid[k] = 0;
    return true;
}

/* Does the engine's hit run on this game for that answer (kHitBlock*, kHitElsewhere = no hit here)? */
inline bool HitRuns(int decided)
{
    return decided != kHitBlock && decided != kHitBlockUnclassified && decided != kHitBlockNotAimed && decided != kHitElsewhere;
}

/* Is that hit on a copy whose wound its own game opens, or nobody does: the wound the engine's hit adds to the copy is taken off? */
inline bool HitWoundOff(int decided) { return decided == kHitLeave || decided == kHitSendOn; }

/* The victim's game, before it queues an arrived MSG_SHOT: victimPlayer is its own classification of its victim; whole: the sender
   decided the whole shot (TakeShot). */
inline bool ShotReceiverApplies(int victimPlayer, bool whole = false) { return whole || victimPlayer != 1; }

/* The shooter's game: our bolt on another game's copy is sent as MSG_SHOT only because the copy is not classified here yet - the
   victim's game may already classify it as a player character, refuse the MSG_SHOT and decide from the copy's bolt there,
   which may not strike it; then the hit lands nowhere. Counted, as melee's meleeKeptUnclassified. */
inline bool SentUnclassified(int shooterMine, int victimMine, int victimPlayer)
{
    return shooterMine == 1 && victimMine == 0 && victimPlayer == -1;
}

/* ---- MSG_SHOT_FIRED ---- */
const int kDecodeOk       = 0;
const int kDecodeTooShort = 1;
const int kDecodeBadUid   = 2;   /* shooter 0, or shooter == target */
const int kDecodeBadAim   = 3;   /* a coordinate not a number or past kAimMax */

struct Fired
{
    unsigned int shooterUid;
    unsigned int targetUid;      /* 0 = no replicated character */
    float        aim[3];         /* the owner's engine's aim point */
    float        targetAt[3];    /* the target's position on the owner's game (0,0,0 for target 0) */
};

inline bool CoordOk(float v) { return v == v && v < kAimMax && v > -kAimMax; }

/* ---- where a copy's bolt leaves ---- */
enum { kLaunchNone = 0, kLaunchMuzzle = 1, kLaunchBare = 2 };   /* no spot near the shooter; the gun's muzzle; as a gun with no model */

/* Is that spot near enough to the shooter to be his gun's? False for a coordinate that is not a number or out of bounds. */
inline bool LaunchNear(const float* spot, const float* shooter)
{
    float d2 = 0.0f;
    for (int i = 0; i < 3; ++i)
    {
        if (!CoordOk(spot[i]) || !CoordOk(shooter[i])) return false;
        const float d = spot[i] - shooter[i];
        d2 += d * d;
    }
    return d2 <= kLaunchNearMax * kLaunchNearMax;
}

/* ---- a turret's fire ---- */
/* why the turret of an arrived fire does not fire here; the drop counters are in this order */
enum
{
    kTurretReadyNow = 0,
    kTurretNoCopy,       /* no copy of the gunner */
    kTurretAreaAway,     /* the turret's area is not loaded */
    kTurretNotFound,     /* its area is loaded, no turret answers to the name */
    kTurretTwo,          /* two or more answer: none is chosen */
    kTurretOther,        /* another kind of turret stands at that place (upgraded or built anew on one game only) */
    kTurretNoGun,        /* the turret has no gun yet */
    kTurretNoModel,      /* the gun's model is not built */
    kTurretNoBolt,       /* the bolt's material did not come with the model */
    kTurretNoAim,        /* the aim point is not in front of the muzzle */
    kTurretNoSpot,       /* the launch spot is not near the turret */
    kTurretFault,
    kTurretWhys
};

/* The first thing a turret's fire lacks, or kTurretReadyNow. */
inline int TurretReady(int gun, int model, int bolt)
{
    if (!gun) return kTurretNoGun;
    if (!model) return kTurretNoModel;
    return bolt ? kTurretReadyNow : kTurretNoBolt;
}

/* Look again for a turret that was missed since `since`, looked for last at `looked`? Many guns may fire in one second: one look
   serves them all. */
inline bool TurretLookDue(unsigned int since, unsigned int looked, unsigned int now)
{
    return (unsigned int)(now - looked) >= ((unsigned int)(looked - since) * 2 >= kFireWaitMs ? kTurretSlowMs : kTurretLookMs);
}

/* Can that change while the fire waits? Two turrets of one name stay two, and a faulted turret is not asked again. */
inline bool TurretWaits(int why) { return why != kTurretReadyNow && why != kTurretTwo && why != kTurretFault; }

/* v turned by the quaternion q (w,x,y,z, the engine's order). */
inline void Turned(const float* q, const float* v, float* out)
{
    const float cx = q[2] * v[2] - q[3] * v[1], cy = q[3] * v[0] - q[1] * v[2], cz = q[1] * v[1] - q[2] * v[0];
    const float dx = q[2] * cz - q[3] * cy, dy = q[3] * cx - q[1] * cz, dz = q[1] * cy - q[2] * cx;
    out[0] = v[0] + 2.0f * (q[0] * cx + dx);
    out[1] = v[1] + 2.0f * (q[0] * cy + dy);
    out[2] = v[2] + 2.0f * (q[0] * cz + dz);
}

/* The turn (w,x,y,z) that points the z axis along dir with no roll: round the up axis, then up or down. false for no direction. */
inline bool TurnAlong(const float* dir, float* q)
{
    const float flat = std::sqrt(dir[0] * dir[0] + dir[2] * dir[2]);
    const float len = std::sqrt(flat * flat + dir[1] * dir[1]);
    if (!CoordOk(len) || len < 1.0e-3f) return false;
    /* cosine and sine of the two angles, then of their halves: the larger half by a root, the smaller from the larger (a root of a
       number near 0 would lose a small angle) */
    const float cy = flat > 1.0e-6f ? dir[2] / flat : 1.0f, sy = flat > 1.0e-6f ? dir[0] / flat : 0.0f;
    const float cp = flat / len, sp = -dir[1] / len;
    float hcy, hsy;
    if (cy >= 0.0f)
    {
        hcy = std::sqrt(0.5f * (1.0f + cy));
        hsy = sy / (2.0f * hcy);
    }
    else
    {
        hsy = std::sqrt(0.5f * (1.0f - cy));
        if (sy < 0.0f) hsy = -hsy;
        hcy = sy / (2.0f * hsy);
    }
    const float hcp = std::sqrt(0.5f * (1.0f + cp)), hsp = sp / (2.0f * hcp);
    q[0] = hcy * hcp;
    q[1] = hcy * hsp;
    q[2] = hsy * hcp;
    q[3] = -hsy * hsp;
    return true;
}

/* The barrel's turn for a fire at aim: round the up axis and up or down, no roll. joint: where the barrel turns; tip: where the bolt
   starts, seen from the joint with the barrel not turned. The start moves with the turn, so not the aim's direction is wanted but the turn
   that brings the point `ahead` in front of the start onto the aim point; both lie equally far from the joint, which gives ahead.
   *muzzle is the start in that turn. false (nothing written) when the aim point is not in front of the start, or so nearly straight above
   or below the joint that no such turn reaches it. */
inline bool TurretTurn(const float* joint, const float* tip, const float* aim, float* turn, float* muzzle)
{
    double d[3];
    for (int i = 0; i < 3; ++i)
    {
        if (!CoordOk(joint[i]) || !CoordOk(tip[i]) || !CoordOk(aim[i])) return false;
        d[i] = (double)aim[i] - joint[i];
    }
    const double x = tip[0], y = tip[1], flat2 = d[0] * d[0] + d[2] * d[2];
    const double zz = flat2 + d[1] * d[1] - x * x - y * y;   /* the point's own z, squared */
    const double ff = flat2 - x * x;                         /* its z once raised, squared */
    if (!(zz > 0.0) || !(ff >= 0.0) || !(flat2 > 1.0e-6)) return false;
    const double z = std::sqrt(zz), f = std::sqrt(ff), r2 = y * y + zz;
    if (z - tip[2] < kTurretMinAim) return false;
    const double up = (d[1] * z - f * y) / r2, level = (f * z + d[1] * y) / r2;                /* the barrel's rise: sine, cosine */
    const double side = (d[0] * f - d[2] * x) / flat2, front = (d[2] * f + d[0] * x) / flat2;  /* and its turn round the up axis */
    if (!(level > 0.0)) return false;
    const float dir[3] = { (float)(side * level), (float)up, (float)(front * level) };
    float q[4], m[3];
    if (!TurnAlong(dir, q)) return false;
    Turned(q, tip, m);
    for (int i = 0; i < 4; ++i) turn[i] = q[i];
    for (int i = 0; i < 3; ++i) muzzle[i] = m[i] + joint[i];
    return true;
}

inline bool FiredUidsOk(const Fired& f) { return f.shooterUid != 0 && f.shooterUid != f.targetUid; }

inline bool FiredAimOk(const Fired& f)
{
    for (int i = 0; i < 3; ++i) if (!CoordOk(f.aim[i]) || !CoordOk(f.targetAt[i])) return false;
    return true;
}

inline bool FiredOk(const Fired& f) { return FiredUidsOk(f) && FiredAimOk(f); }

inline void PutU32(char* p, unsigned int v) { for (int i = 0; i < 4; ++i) p[i] = (char)((v >> (8 * i)) & 0xFF); }
inline unsigned int GetU32(const char* p)
{
    unsigned int v = 0;
    for (int i = 0; i < 4; ++i) v |= (unsigned int)(unsigned char)p[i] << (8 * i);
    return v;
}
inline void PutF32(char* p, float f) { unsigned int v = 0; std::memcpy(&v, &f, 4); PutU32(p, v); }
inline float GetF32(const char* p) { const unsigned int v = GetU32(p); float f = 0.0f; std::memcpy(&f, &v, 4); return f; }

/* false (nothing appended) for a message that would not decode. */
inline bool Encode(std::vector<char>* b, const Fired& f)
{
    if (b == 0 || !FiredOk(f)) return false;
    const size_t at = b->size();
    b->resize(at + kWireSize);
    char* p = &(*b)[at];
    PutU32(p, f.shooterUid);
    PutU32(p + 4, f.targetUid);
    for (int i = 0; i < 3; ++i)
    {
        PutF32(p + 8 + 4 * i, f.aim[i]);
        PutF32(p + 20 + 4 * i, f.targetAt[i]);
    }
    return true;
}

/* *out is written only on kDecodeOk. */
inline int Decode(const char* p, size_t n, Fired* out)
{
    if (p == 0 || n < kWireSize) return kDecodeTooShort;
    Fired f;
    f.shooterUid = GetU32(p);
    f.targetUid = GetU32(p + 4);
    for (int i = 0; i < 3; ++i)
    {
        f.aim[i] = GetF32(p + 8 + 4 * i);
        f.targetAt[i] = GetF32(p + 20 + 4 * i);
    }
    if (!FiredUidsOk(f)) return kDecodeBadUid;
    if (!FiredAimOk(f)) return kDecodeBadAim;
    *out = f;
    return kDecodeOk;
}

/* Where a bolt starts that starts ahead of the joint, seen from the joint as tip is: along the tip's own direction. false (out is the
   tip) when the tip is the joint. */
inline bool TurretAhead(const float* tip, float* out)
{
    const float len = std::sqrt(tip[0] * tip[0] + tip[1] * tip[1] + tip[2] * tip[2]);
    const bool ok = CoordOk(len) && len > 1.0e-3f;
    for (int i = 0; i < 3; ++i) out[i] = ok ? tip[i] / len * kTurretAhead : tip[i];
    return ok;
}

/* The shooter's game's word that the target's game decides the whole shot: one byte right behind the 32, before a turret. */
const unsigned char kTailWhole = 2;
inline void EncodeWhole(std::vector<char>* b) { b->push_back((char)kTailWhole); }
inline int DecodeWhole(const char* p, size_t n) { return (p != 0 && n > kWireSize && (unsigned char)p[kWireSize] == kTailWhole) ? 1 : 0; }

/* The turret a fire came from, behind that. key "": no turret. */
struct Turret
{
    char key[kTurretKeyMax + 1];     /* the turret's position key */
    char outer[kTurretKeyMax + 1];   /* the key of the building it stands in or on, "" none */
    int  ahead;                      /* 1: the shooter's engine started this bolt kTurretAhead in front of the joint */
};
const unsigned char kTailTurret = 1;
const unsigned char kTurretFlagAhead = 1;

inline void TurretClear(Turret* t) { std::memset(t, 0, sizeof(*t)); }

/* A key's length when it can travel, else -1: no control characters (a record's name may hold any letter), at most kTurretKeyMax. */
inline int TurretKeyLen(const char* s, int cap)
{
    int n = 0;
    while (n < cap && s[n] != 0)
    {
        if ((unsigned char)s[n] < 0x20 || (unsigned char)s[n] == 0x7F) return -1;
        ++n;
    }
    return n <= kTurretKeyMax ? n : -1;
}

/* Behind an encoded fire (and its kTailWhole). false (nothing appended) for no turret or a key that can not travel. */
inline bool EncodeTurret(std::vector<char>* b, const Turret& t)
{
    const int n = TurretKeyLen(t.key, kTurretKeyMax + 1), m = TurretKeyLen(t.outer, kTurretKeyMax + 1);
    if (b == 0 || n <= 0 || m < 0) return false;
    b->push_back((char)kTailTurret);
    b->push_back((char)n);
    b->insert(b->end(), t.key, t.key + n);
    b->push_back((char)m);
    b->insert(b->end(), t.outer, t.outer + m);
    b->push_back((char)(t.ahead ? kTurretFlagAhead : 0));
    return true;
}

/* The turret behind a decoded fire (p, n: the whole message). 1 and *out; 0 the message ends before one; -1 a tail that is
   cut or bad. *out names no turret unless 1. */
inline int DecodeTurret(const char* p, size_t n, Turret* out)
{
    TurretClear(out);
    if (p == 0 || n <= kWireSize) return 0;
    Turret t;
    TurretClear(&t);
    size_t at = kWireSize + (size_t)DecodeWhole(p, n);
    if (at >= n) return 0;
    if ((unsigned char)p[at++] != kTailTurret) return -1;
    char* const to[2] = { t.key, t.outer };
    for (int k = 0; k < 2; ++k)
    {
        if (at >= n) return -1;
        const size_t len = (size_t)(unsigned char)p[at++];
        if (len > (size_t)kTurretKeyMax || len > n - at || (k == 0 && len == 0)) return -1;
        if (len != 0) std::memcpy(to[k], p + at, len);
        if (TurretKeyLen(to[k], kTurretKeyMax + 1) != (int)len) return -1;
        at += len;
    }
    if (at < n && ((unsigned char)p[at] & kTurretFlagAhead) != 0) t.ahead = 1;
    *out = t;
    return 1;
}

/* The aim point here for an arrived fire: the owner's aim point, moved with its target by how far that target stands here from
   where it stood on the owner's game (hereAt, when haveHere: the target's character here and its position read). Returns 1
   moved, 0 the owner's aim point as sent (target 0, the target not here, or a moved point out of bounds). */
inline int AimHere(const Fired& f, int haveHere, const float* hereAt, float* out)
{
    for (int i = 0; i < 3; ++i) out[i] = f.aim[i];
    if (f.targetUid == 0 || !haveHere || hereAt == 0) return 0;
    float m[3];
    for (int i = 0; i < 3; ++i)
    {
        if (!CoordOk(hereAt[i])) return 0;
        m[i] = f.aim[i] + (hereAt[i] - f.targetAt[i]);
        if (!CoordOk(m[i])) return 0;
    }
    for (int i = 0; i < 3; ++i) out[i] = m[i];
    return 1;
}

/* An arrived fire whose copy is still not ready: true once it has waited kFireWaitMs (it is dropped, counted). */
inline bool FireWaitOver(unsigned int arrivedAt, unsigned int now) { return (unsigned int)(now - arrivedAt) >= kFireWaitMs; }

}   /* namespace shotgate */
