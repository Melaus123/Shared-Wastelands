/* src/common/clockmath.h - THE CLOCK ARITHMETIC, AND NOTHING ELSE (P7u, design-clock46 2a).
 *
 * THE ONE RULE THIS FILE EXISTS TO ENFORCE: nothing in here reads engine memory, reads a global, calls the
 * operating system or includes an Ogre, ENet or Windows header. Everything is a pure function of its
 * arguments. That is not tidiness - it is what makes review-p7j H-1's post-condition ("the throttle can never
 * write a lower time") a swept ASSERTION in an offline test program rather than a claim in a comment. The same
 * translation unit is compiled into the game plugin, into the notebook (SharedWastelandsServer.exe) and into the offline
 * test exe, so the three cannot hold different constants or different arithmetic.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for, no >> template closer.
 */
#ifndef COOP_COMMON_CLOCKMATH_H
#define COOP_COMMON_CLOCKMATH_H

#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace coopclock {

/* What one pass decided. `writeAbs` is meaningful only for kClockJump, kClockThrottle and kClockForwardSet. */
enum ClockActKind
{
    kClockNothing      = 0,   /* inside the dead band, or the engine advanced nothing since the last pass */
    kClockJump         = 1,   /* THE ONE JOIN JUMP - either direction, any size: the world server's day decides (owner 2078, 2026-12-09) */
    kClockThrottle     = 2,   /* forward, bounded by a fraction of the MEASURED engine advance */
    kClockForwardSet   = 3,   /* behind by more than the throttle band - one forward set */
    kClockAheadNoWrite = 4,   /* this game is ahead of the shared clock: nothing is written, ever */
    kClockOverBound    = 5    /* a forward set past the 24-hour bound - refused and reported */
    /* 6 was kClockJumpOverBound, the seven-day refusal of a BACKWARD join jump; retired by owner 2078 (2026-12-09): the save is
       only a backup, so a joining game ahead of the world takes the world's day at any distance. */
};

struct ClockAct
{
    int    kind;               /* one of ClockActKind */
    double writeAbs;           /* the ABSOLUTE clock+0xA0 value to write */
    double gapMinutes;         /* SIGNED: POSITIVE = this game is BEHIND the shared clock */
    double engineAdvanceHours; /* MEASURED: localAbs - prevLocalAbs, or < 0 when there is no previous pass */
    double capHours;           /* the per-pass cap that bounded this write (0 when none applied) */
};

/* ONE struct so the test exe and the plugin cannot hold different constants. */
struct ClockTuning
{
    double deadBandMinutes;      /* 1.0   - below what the in-game clock face resolves */
    double throttleFraction;     /* 0.5   - "gentle": the sun moves at most 1.5x while a gap is open */
    double forwardSetMinutes;    /* 30.0  - above this a behind-gap is SET rather than throttled */
    double forwardBoundHours;    /* 24.0  - review-p7j H-3: a forward set beyond this is refused, not made */
    /* joinBoundMinutes (seven in-game days, P8a / amendment 46c) is retired with kClockJumpOverBound: owner 2078
       (2026-12-09) - the world server's day always decides and the seven-day gap has no meaning any more. */
};
ClockTuning ClockDefaultTuning();

/* THE WHOLE DECISION, AND THE ONLY PLACE IT IS MADE.
     localAbs      - clock+0xA0 as read THIS pass
     sharedAbs     - the notebook's clock, interpolated to now
     prevLocalAbs  - clock+0xA0 as it stood when the PREVIOUS pass ENDED (after our own write);
                     < 0.0 means "no previous pass in this world epoch" -> no throttle this pass
     joinJumpOwed  - 1 = this game has not yet adopted this world's clock
   POST-CONDITION, asserted by the offline suite over a swept grid:
     kind == kClockThrottle || kind == kClockForwardSet  ==>  out.writeAbs >= localAbs
   i.e. the throttle can never produce a lower time. The JUMP can, and only the jump.
   P7w (F582 / review-p7u H-1) - AND THE POST-CONDITION IS NOW ACTUALLY WHAT THE CALLER RELIES ON.
   Until P7w the caller routed kClockForwardSet to ClockJoinSetPod, which re-read nothing and refused
   nothing, so this swept property held of the arithmetic and was DISCARDED at the write. Both writing
   kinds now go through ONE writer during play - store.cpp's ClockAdvanceToPod - which re-reads
   day + controller+0x1C at the moment of the write and refuses a target below it. This comment used to
   describe a guarantee only half the code kept. */
ClockAct ClockDecide(double localAbs, double sharedAbs, double prevLocalAbs,
                     int joinJumpOwed, const ClockTuning& t);

/* The notebook's clock, interpolated from the last CLOCK message to now. Pure - the clock reading is the
   caller's. Returns < 0 when there is no shared clock. */
double ClockSharedHoursAt(double srvHours, double srvAtMs, double nowMs,
                          float srvSpeed, float hourRealSeconds);

/* THE GAME SPEEDS A WORLD MAY RUN AT. 0 is pause; any finite multiplier above 0 up to kClockSpeedMax is a pace.
   The engine's own buttons set 0, 1, 2 and 5; a speed mod sets others (3, 10, 0.5 ...), and every one of them is
   a vote like a button's. What the range still protects: the value arrives as a raw f32 from the wire (the vote
   up, the CLOCK down) and from the engine's speed global, so NaN, infinities, negatives and absurd tempos are
   refused - a negative pace would run the shared clock backward and a huge one would leap it by days per second.
   ONE predicate, used by store.cpp's vote note, the speedvote lever and the world server's OnSpeedVote. */
const float kClockSpeedMax = 50.0f;
int ClockSpeedIsValid(float speed);
/* SPEEDVOTE, world-server message 40, up only (5 bytes since world-server protocol 229): {f32 the choice, u8 pressed}. The choice is a
   speed, or one of the two values below that are not one. `pressed` 1 = the player chose it now: a key, a speed button, or a speed mod
   they use (what the "speed not used" line answers); 0 = the game sends it by itself: a menu's, build mode's or a load's pause and the
   older choice given back after it, a standing choice sent again (a link that came back, a changed rule), a withdrawal. Only a pressed
   one is ever named in chat. */
const std::size_t kSpeedVoteBytes = 5;
void SpeedVoteEncode(char out5[5], float choice, int pressed);
/* 1 = read; 0 for n < 5 (nothing written). *pressed is 1 only for the byte 1. The choice is not judged here (ClockSpeedIsValid). */
int SpeedVoteDecode(const char* p, std::size_t n, float* choice, int* pressed);
/* THE GAME'S HALF OF `pressed`: is the choice that is owed to the world server one the player pressed? `pressed` = that; `worldLinked` =
   the world open now has been open with the link up; `pause` = the player's standing choice is a pause they pressed; `covered` = a menu's
   or a load's pause stands over their choice. One step per event:
     kVpChosen       the player chose `speed` (arg = the link is up now): pressed, also while the link is away from a world that had it.
                     In a world that never had the link it is not: it was not made in the session.
     kVpOwn          a menu's or a load's pause was put over the player's choice: not pressed
     kVpBack         the player's choice was given back after it: pressed if it is such a pause
     kVpAgain        the standing choice is published again (a new link): the same. The world server says a standing pause once, so it is
                     said again only where the link dropped in between
     kVpSent         a SPEEDVOTE went out (arg = SpeedVoteCounted then): a counted one spends it - the same choice sent later is no press
     kVpWorldLinked  this world is open with the link up
     kVpWorldClosed  this world closed: nothing of it is carried into the next
   The link going down is no event: a press waits through it. A null state does nothing. */
struct VotePress { int pressed; int worldLinked; int pause; int covered; };
const int kVpChosen = 1, kVpOwn = 2, kVpSent = 3, kVpWorldLinked = 4, kVpWorldClosed = 5, kVpBack = 6, kVpAgain = 7;
void VotePressStep(VotePress* s, int event, int arg, float speed = 1.0f);   /* speed: kVpChosen only */
/* Does the world server count a choice sent now? `linkUp` = the link is up and welcomed, `clockSeen` = a CLOCK on this link said the mode
   (so `mode` is this world's), `inWorldThere` = the world server's own list of players on this link has this game in the world. Under
   Latest choice wins it takes every welcomed game's choice; under every other mode only those of the games in the world. */
int SpeedVoteCounted(int linkUp, int clockSeen, int mode, int inWorldThere);
/* 1 = the owed choice waits, unsent: it is a press and the world server would not count it yet. What is no press goes as soon as it can. */
int SpeedVoteWaits(int pressed, int counted);
/* A SPEEDVOTE of this value is not a speed: the sending game's world closed, and the world server drops that game's choice as it
   does at a disconnect (world-server protocol 136). ClockSpeedIsValid refuses it, so it can never be read as a choice. */
const float kSpeedVoteWithdrawn = -1.0f;
/* T-1499 (owner 1929 a, world-server protocol 179): a SPEEDVOTE of this value is not a speed either - it is an unpause under Latest
   choice wins, and the world server answers it with the speed the world ran at before its last pause (LatestSpeedPress). A game
   sends it only under that mode; under any other mode an unpause sends the presser's own last speed, as before. ClockSpeedIsValid
   refuses it. */
const float kSpeedVoteResume = -2.0f;
/* 1 for the four speeds the engine's own buttons set (0, 1, 2, 5) - for log text only; nothing is refused by it. */
int ClockSpeedIsBuiltIn(float speed);

/* A SPEED CHANGE NO GAME BUTTON MADE (a speed mod). The memory the main-thread tick keeps about the engine's speed
   global, and the transitions that change it - pure, so every path that moves it is an offline test. */
struct LiveSpeedMemo
{
    float        lastSeen;     /* the global after the last change this mod accounts for; < 0 = nothing recorded */
    float        appliedFor;   /* the world speed of this game's own apply, kept ONLY while that apply is the last
                                  recorded change (any later note clears it); < 0 = none */
    float        pending;      /* the latest speed-mod value that had to wait for the adoption gap; < 0 = none */
    unsigned int adoptAt;      /* tick ms (GetTickCount, wraps at 49.7 days - only differences are taken) of the last adoption */
    unsigned int holdAt;       /* tick ms the last hold began */
    int          adopted;      /* adoptAt is set */
    int          held;         /* holdAt is set */
    int          holding;      /* 1 = the last adoption is held until the world answers */
};
/* Nothing recorded: the next note starts the memory. At a link drop, a world teardown and process start. */
void LiveSpeedMemoReset(LiveSpeedMemo* m);
/* A change this mod accounts for (an engine setter call, an engine-held pause, a resync while no decision runs). */
void LiveSpeedNoteSeen(LiveSpeedMemo* m, float seen);
/* This game set the engine to the world's speed `srv`; `seenAfter` is the global read straight after. */
void LiveSpeedNoteApplied(LiveSpeedMemo* m, float seenAfter, float srv);
/* A speed-mod value arrived inside the adoption gap: it is kept as the value the next adoption sends. */
void LiveSpeedNoteWaited(LiveSpeedMemo* m, float live);
/* An adoption was made at nowMs; `seenNow` is the global at that moment. It is HELD (left on the engine until the world
   answers) only when this game's vote counts (`voteCounts`: TimeModePressCounts for the world's GAME SPEED CONTROL) and no
   other hold began within kClockSpeedRevoteMs. */
void LiveSpeedNoteAdopted(LiveSpeedMemo* m, float seenNow, unsigned int nowMs, int voteCounts);
/* The value an adoption sends: the global itself when it holds a speed-mod change nothing accounts for, else the kept one. */
float LiveSpeedAdoptValue(const LiveSpeedMemo& m, float live);

/* What the tick does with the global this frame, while linked, in a live world, with no engine-held pause:
     live        the speed global now
     srv         the world's speed from the notebook's CLOCK (0 = the world is paused)
     myVote      this player's standing vote
     nowMs       tick ms (wrapping; only differences are taken)
     answered    1 = a CLOCK arrived after the vote the last adoption sent went out
   kLiveSpeedAdopt   - the global moved to a valid non-zero speed nothing here accounts for and it is a NEW setting (or the
                       same setting restated after kClockSpeedRevoteMs), or a kept value is waiting, and the adoption gap
                       has passed: LiveSpeedAdoptValue becomes this player's vote, sent as a button press is.
   kLiveSpeedWait    - such a change came inside kClockSpeedAdoptGapMs of the last adoption: the caller keeps the value
                       (LiveSpeedNoteWaited) for the next adoption and, unless a hold is running, sets the world's speed -
                       a mod that keeps changing never keeps this game off the world's speed for longer than one hold.
   kLiveSpeedHold    - a held adoption is waiting for the world's answer (no CLOCK since its vote went out, and at most
                       kClockSpeedVoteHoldMs) and the global still holds it: nothing is done.
   kLiveSpeedApply   - the global differs from the world's speed and none of the above holds: the world's speed is set
                       again (the notebook's answer won, the vote does not count, a pause nobody voted for, a speed
                       outside 0..kClockSpeedMax, or an accounted change such as a button press while unlinked).
   kLiveSpeedNothing - the global holds the world's speed; or the last recorded change was this game's own apply of this
                       same world speed and the engine kept a different value - setting it again would change nothing. */
enum ClockLiveSpeedAct { kLiveSpeedNothing = 0, kLiveSpeedApply = 1, kLiveSpeedAdopt = 2, kLiveSpeedHold = 3, kLiveSpeedWait = 4 };
const unsigned int kClockSpeedVoteHoldMs = 2000;    /* a hold's ceiling when no CLOCK comes back (the notebook answers at once) */
const unsigned int kClockSpeedRevoteMs   = 10000;   /* a restated refused speed is re-sent, and a new hold may begin, at most this often */
const unsigned int kClockSpeedAdoptGapMs = 250;     /* adoptions are at least this far apart */
int ClockLiveSpeedDecide(const LiveSpeedMemo& m, float live, float srv, float myVote, unsigned int nowMs, int answered);
/* Does an engine setter call that passed through to the engine count as accounted (lastSeen follows it)? A call from
   inside the game's own image is the engine (a window, a load, the character editor); a call from this mod's own module is
   this mod's own write and never a vote; a pause, or a call that ends an engine-held pause, is the engine's or another
   mod's own window and never a pace. Only a non-zero speed set from ANOTHER module with no engine pause up - a speed mod's
   own code - is left for ClockLiveSpeedDecide to adopt. (This mod's own writes go through the trampoline and never reach
   the detour; they are recorded where they are made - store.cpp ClockOwnSpeedWrite.) */
int ClockSetterCallAccounted(int callerInGameImage, int callerThisMod, float speed, int engineHeldBefore);

/* MSG_CLOCK down the link, both ends. 14 bytes - THE SHAPE DOES NOT CHANGE (design-clock46 6).
   ClockParseDown returns 0 for n < 13 and writes NONE of its out-parameters in that case; 1 for n >= 13,
   reading seedState only when n >= 14 (a notebook one protocol behind still carries a usable clock). */
void ClockEncodeDown(char out14[14], double hours, float speed,
                     unsigned char modeByte, unsigned char seedState);
int  ClockParseDown(const char* p, std::size_t n, double* hours, float* speed,
                    unsigned char* modeByte, unsigned char* seedState);

/* THE NOTEBOOK'S SIDE. What one game's reported clock does to this world's clock - and it only ever moves it
   FORWARD (decision 46). Owner 2078 (2026-12-09): only an UNSEEDED world takes a game's clock at a join; after
   that the world's day decides, and only a running game's live clock (play-time drift) moves it forward. */
enum ClockPullKind
{
    kPullIgnore        = 0,   /* a join-time clock into a seeded world, or a game behind / level with this world: this world does not move */
    kPullSeed          = 1,   /* this world had no clock at all: take that game's */
    /* 2 was kPullWindowAdvance (the seed window's forward advance to a joiner) - retired by owner 2078, 2026-12-09 */
    kPullPlayForward   = 3,   /* during play and ahead by less than the bound: move forward by that much */
    kPullOverBound     = 4,   /* ahead by more than the 24-hour MISMATCH width - refused (review-p7j H-3) */
    kPullRateLimited   = 5    /* P7w (F583): ahead by more than the per-pass bound - move forward BY the bound */
    /* 6 was kPullSeedOverBound (the seven-day seed bound) - retired by owner 2078, 2026-12-09 */
};
/* P7w, folding F583 / review-p7u H-2. THE PER-PASS BOUND IS A RATE LIMIT, NOT A REFUSAL: above it this world
   advances BY the bound each pass, so each write stays bounded and the gap converges. An outright refusal is
   kept only at mismatchBoundMinutes (24 in-game hours), where the diagnosis is "two saves, one notebook folder".
   joinTime = 1 for a clock a game brings to a join (the HELLO-carried one): it can only seed. */
int ClockPullDecide(double shared, int seeded, int joinTime, double fromGame,
                    double pullBoundMinutes, double mismatchBoundMinutes, double* newSharedOut);

/* THE NOTEBOOK'S PACE, decision 45's two modes. ENetPeer* becomes void* - the peers are identities in this
   function and nothing else, so this compiles with no ENet header in sight. `consensus` is 1 for timemode
   consensus, 0 for fixed. `lastRealSpeed` is what a RESTING notebook publishes: review-p7e H-3 - publishing 0
   told the next game to link that the world was paused. */
float EffectiveSpeedFrom(const std::vector<void*>& order,
                         const std::map<void*, float>& votes,
                         int consensus, float lastRealSpeed);

/* THE GAME SPEED CONTROL RULE (the world's `timemode`) as the CLOCK's mode byte carries it. rules.txt and GAME OPTIONS name
   the five by their words (rulesfile.h Words): fixed "Admin only", consensus "Slowest wins", vote "Everyone agrees",
   latest "Latest choice wins", locked "Normal speed only". */
const int kTimeModeAdmin   = 0;   /* `fixed`: the last speed an admin in the world chose; no admin in the world = 1x */
const int kTimeModeSlowest = 1;   /* `consensus`: the slowest choice among the games in the world */
const int kTimeModeAgree   = 2;   /* `vote`: the speed every game in the world chose; any disagreement = 1x */
const int kTimeModeNormal  = 3;   /* `locked`: always 1x */
const int kTimeModeLatest  = 4;   /* `latest` (T-1499, owner 1910 / 1927-1931): the speed the last accepted press in the world chose; kept
                                     when its chooser leaves; an unpause resumes the speed from before the pause */
const int kTimeModeCount   = 5;
/* THE ONE PLACE A WORLD WITH NO STORED GAME SPEED CONTROL IS DECIDED (T-1423, owner 1770, 2026-11-18): Slowest wins. The world
   server writes a missing `timemode` row at this mode's word, and GAME OPTIONS' row default is the same word (the suite checks
   the two agree). A world whose rules name a mode keeps it. */
const int kTimeModeAbsent  = kTimeModeSlowest;
/* "fixed" / "consensus" / "vote" / "locked" / "latest" -> the mode byte; -1 for any other text */
int TimeModeOfWire(const char* wire);
/* the mode byte -> its `timemode` value; "" for a byte no mode has */
const char* TimeModeWire(int mode);

/* THE WORLD'S SPEED under `mode`. `inWorld` = the games in the world now, in connection order (a game connected but at the
   title screen or loading is not one); `admins` = the games that are an admin now (only those also in the world count);
   `votes` = each game's latest choice (0 = paused); `voteSeq` = when each choice was made (larger = later), present only for
   a choice made while that game was an admin. With no game in
   the world the world rests and `lastRealSpeed` is kept, as EffectiveSpeedFrom does.
     Admin only         the choice with the largest voteSeq among the admins in the world (a game with no voteSeq made its
                        latest choice while not an admin and is skipped); no admin in the world, or none of them has a
                        choice made as an admin = 1x.
     Slowest wins       EffectiveSpeedFrom over the games in the world (a game that never chose is not counted).
     Everyone agrees    the speed every game in the world chose, a pause being one (owner 1351 a: the world pauses only
                        when every game in it paused), a game that never chose counting as 1x; any disagreement = 1x.
     Normal speed only  1x; nobody can pause (owner 1351 a).
     Latest choice wins `latestSpeed` - the world's one stored value, the speed the last accepted press chose (LatestSpeedPress);
                        no game's own vote is read, so a chooser that leaves or withdraws does not change it (owner 1928 a).
   The six-argument form is the seven-argument one with latestSpeed 1x (the four older modes never read it). */
float WorldSpeedFor(int mode, const std::vector<void*>& inWorld, const std::vector<void*>& admins,
                    const std::map<void*, float>& votes, const std::map<void*, long long>& voteSeq, float lastRealSpeed);
float WorldSpeedFor(int mode, const std::vector<void*>& inWorld, const std::vector<void*>& admins,
                    const std::map<void*, float>& votes, const std::map<void*, long long>& voteSeq, float lastRealSpeed,
                    float latestSpeed);

/* T-1499 LATEST CHOICE WINS: the world server's one stored value. `speed` = the speed last chosen by a player (0 = paused);
   `beforePause` = the speed the world ran at before its last pause (what a RESUME vote gives back; always above 0). */
struct LatestSpeed { float speed; float beforePause; };
/* the world entered the mode (or the world server started in it): the world's speed at that moment becomes the stored one; a
   paused or unusable speed leaves `beforePause` at 1x */
void LatestSpeedSeed(LatestSpeed* s, float worldSpeed);
/* what one accepted press did to the stored value */
const int kSpeedChangeRefused = -1, kSpeedChangeNone = 0, kSpeedChangePaused = 1, kSpeedChangeUnpaused = 2, kSpeedChangeSet = 3;
/* One press `vote` under Latest choice wins: 0 pauses (the speed before it is kept for a resume); kSpeedVoteResume unpauses to that
   speed (no change when the world is not paused); any other valid speed is set (a set while paused is a set, not an unpause).
   *oldOut (may be null) = the stored speed before the press. A vote that is not a speed and not a resume is kSpeedChangeRefused
   and changes nothing. */
int LatestSpeedPress(LatestSpeed* s, float vote, float* oldOut);
/* the kind's word for logs: "none" / "paused" / "unpaused" / "set" / "refused" */
const char* SpeedChangeKindName(int kind);

/* WHO CHANGED THE WORLD'S SPEED (owner 2265). Under Slowest wins the world server works out the speed in force just before and just after
   each choice that arrives, so whatever else moves the speed (a player leaving or withdrawing, a player entering the world, a changed
   rule, the world server's start) is in both or in neither and names nobody. */
/* what the world's speed did: kSpeedChangeNone (the same speed), kSpeedChangePaused (to 0), kSpeedChangeUnpaused (from 0, to whatever
   speed the choices now give), kSpeedChangeSet (one speed to another) */
int WorldSpeedChangeKind(float before, float after);
/* the kind every game in the world is told, naming the chooser: `kind` (what the choice did to the world's speed) for a pressed choice
   (SPEEDVOTE's byte) under Slowest wins or Latest choice wins; else kSpeedChangeNone - nobody is told */
int SpeedChangeSaid(int mode, int pressed, int kind);
/* the same for one choice under Slowest wins, where a pause holds the world whoever else holds it too: a pressed pause is said as Paused
   once while it stands, also over a world that stood at 0 already, so the chat names everybody who holds it. *pauseSaid = that game's
   standing pause has been said, 0 = none, else its place in the order they were said (`order`, above 0, is given to this one); it goes with the choice (a speed above 0 clears it, and the caller drops it where the choice is dropped).
   `inWorld` = that game is in the world (another's pause holds nothing). `before` / `after` = the speed in force around the choice. */
int SlowestChoiceSaid(long long* pauseSaid, long long order, int inWorld, int pressed, float chosen, float before, float after);
/* Slowest wins, after SlowestChoiceSaid: a pressed choice let go of that player's own said pause (`ownSaid` = its mark before the choice) and
   the world still stands at 0. Returns the row of the player to say Paused for again: the newest said pause still standing of a game in the
   world; -1 = nobody (only a menu's or a load's pause holds it, or no such choice). Row i = one other game: its mark, and whether it is in the world. */
int SlowestStillHolds(long long ownSaid, int pressed, float chosen, float after, const std::vector<long long>& pauseSaid, const std::vector<int>& inWorld);

/* T-1499 (owner 1930 a) SPEED_CHANGED, world-server message 106 (the next after OWNREC 105), down only, world-server protocol 179:
   after the world server accepts a press under Latest choice wins or Slowest wins that CHANGES the world's speed it tells every game in
   the world who did it. 9 bytes: {u32 slot of the presser, u8 kind (kSpeedChangePaused / Unpaused / Set), f32 the world's new speed}.
   Each game shows ONE grey chat line (SpeedChangedLine) while its world is under one of those two modes and ignores the message under
   any other mode. */
const unsigned int kMsgSpeedChanged = 106u;
const std::size_t kSpeedChangedBytes = 9;
void SpeedChangedEncode(char out9[9], unsigned int slot, int kind, float speed);
/* 1 = decoded; 0 for n < 9, a kind that is not paused / unpaused / set, or a speed ClockSpeedIsValid refuses (nothing written) */
int SpeedChangedDecode(const char* p, std::size_t n, unsigned int* slot, int* kind, float* speed);
/* a speed as the speed buttons show it: "2", "0.5", "1.25" (no trailing zeros, no trailing point) */
std::string SpeedWords(float speed);
/* "<name> paused the game." / "<name> unpaused the game." / "<name> set the game speed to <n>x."; "" for any other kind */
std::string SpeedChangedLine(int kind, const std::string& name, float speed);
/* T-1499 review fold - the game's Latest choice wins decisions, kept here so the suite sweeps them:
   UnpauseSendsResume  1 = an unpause goes up as a RESUME: only while linked AND a CLOCK on THIS link said Latest choice wins (the mode
                       a CLOCK on an earlier link or a closed world said does not count); 0 = the player's own last speed, as before.
   SpeedChangedShown   1 = a SPEED_CHANGED is said in chat: Latest choice wins or Slowest wins, with a world open here; 0 = ignored.
   MenuRestoreSends    1 = a menu closing sends the player's choice from before the menu back up; 0 under Latest choice wins, where
                       it would be a press nobody made (the choice is put back here, not sent).
   LatestLeftRepublish 1 = a CLOCK whose mode moves from Latest choice wins to another mode: a standing choice this link did not
                       send under Latest choice wins is owed to the world server again.
   ResumeVoteHeld      1 = an owed unpause is held back this frame (nothing sent, still pending): the link is up but no CLOCK has
                       arrived on THIS link yet, so it is not known whether it is a RESUME (re-check fold 2: an unpause whose send
                       failed while the old link was dropping would otherwise go up on the new link as the player's own speed). */
int UnpauseSendsResume(int linked, int clockSeenThisLink, int mode);
/* A player's unpause or speed press lifts a stray pause flag, as one press does in single player. While linked a press is only a vote
   and the speed sync acts only when the engine's speed differs from the world's, so a pause flag left set at the world's speed stays up
   with nothing to clear it. 1 = the press also sets the world's speed in the engine (which clears the flag): linked, a world live, the
   flag read set (1; 0 clear, -1 unreadable), the world's speed above 0 (a world at 0 is a real pause), the zone manager's loading field
   0 (1..5 a load's steps hold the pause; -1 unreadable counts as a hold) and no host-left pause held. 0 otherwise - not linked, the
   press goes to the engine itself, as in single player. */
int PressLiftsPauseFlag(int linked, int inWorld, int flag, float srvSpeed, int loadField, int hostLeftHold);
int SpeedChangedShown(int mode, int worldOpen);
int MenuRestoreSends(int mode);
int LatestLeftRepublish(int oldMode, int newMode);
int ResumeVoteHeld(int resumeOwed, int linkUp, int clockSeenThisLink);

/* 1 = this game's own choice (`speed`; 0 is a pause) can move the world's speed under `mode`, 0 = it never can. A game that is
   not an admin now cannot under Admin only (its pause included); under Normal speed only none can, a pause included. Under Slowest wins
   and Everyone agrees every choice counts, and the other games' choices decide whether it is used. Under Latest choice wins every
   press counts and is used (T-1499). */
int TimeModePressCounts(int mode, int adminNow, float speed);

/* A SPEED PRESS THE WORLD DID NOT USE. After a press went up the world server's CLOCKs are compared with the choice; the first
   CLOCK may have left the world server before the press arrived, so a difference counts from the second one on.
   `clocksSinceSend` = CLOCKs received since the press went up. */
const int kSpeedPressWait = 0, kSpeedPressTaken = 1, kSpeedPressNotTaken = 2;
int SpeedPressAnswer(float chosen, float worldSpeed, long long clocksSinceSend);
/* the grey chat line that says why (mock-up 8), to the pressing player only and at most once per kSpeedLineGapMs; "" for a
   byte no mode has and for Latest choice wins (every press is used there; T-1499) */
const unsigned int kSpeedLineGapMs = 30000;
const char* SpeedNotTakenLine(int mode);
/* 1 = the line may be said now: never said yet, or said kSpeedLineGapMs ago or more (an unsigned difference: the tick count wraps) */
int SpeedLineDue(int saidBefore, unsigned int lastSaidMs, unsigned int nowMs);

/* T-288 (owner rule 2026-09-29, industry standard): a conversation window must not pause a multiplayer session.
   DialogueWindow::show calls GameWorld::userPause(true) and DialogueWindow::hide calls userPause(false). `site` is
   1 for show's call, 2 for hide's, anything else = not a conversation call. `linked` is 1 while this game is in a
   session (a host playing alone included). `*suppressed` pairs the two halves: an opening pause skipped in a
   session raises it, so only that window's closing unpause is skipped; an opening pause outside a session is a
   REAL pause, lowers it, and its closing unpause passes through and lifts it. Returns 1 = let the call through to
   the engine (today's behaviour), 0 = skip it. */
int DialoguePauseLetThrough(int site, int linked, int* suppressed);

/* T-927 (owner rules 2026-10-19 'Menus never stop the world in multiplayer' and 2026-10-30 'Menu pause only with
   slowest time wins'): the game menu (Esc) and build mode stop nobody's world in a session. Each reaches the engine
   through GameWorld::togglePause from one call site: the menu's show pauses (only when the game was running), its
   hide unpauses (only when its show paused), build mode's entry pauses, its exit always unpauses. `site` names the
   call; anything else is kMenuSiteNone and always passes. */
const int kMenuSiteNone = 0, kMenuSiteMenuOpen = 1, kMenuSiteMenuClose = 2, kMenuSiteBuildEnter = 3, kMenuSiteBuildLeave = 4;
const int kMenuSiteCount = 5;
/* the answer: pass the call to the engine (today's behaviour); skip it; skip it and cast this player's pause vote;
   skip it and give this player back the speed choice they had before the menu's vote */
const int kMenuPass = 0, kMenuSkip = 1, kMenuSkipVote = 2, kMenuSkipRestore = 3;
/* `menuSkipped` / `buildSkipped`: that menu's opening pause was skipped, so only its closing unpause is skipped too
   (an opening pause outside a session is a REAL pause, and its closing unpause passes through and lifts it - T-288's
   pairing). `voteHeld`: a menu's pause vote stands for this player and is owed back when the last menu holding it
   closes. `menuOpen`: the game menu is open in a session, in a world - its vote follows this, not its togglePause
   calls, because the menu's show calls togglePause only when the game is running (an Esc opened over a world another
   player's vote has paused makes no call, and neither does its hide). An NPC conversation window is NOT a pause vote
   (T-1386, owner 2026-11-16: T-978 C's window vote removed); its own pause stays skipped in a session (T-288).
   `loadHeld` (T-1550): the game's own area-loading pause holds the vote too (LoadPauseNoteStart .. LoadPauseTick); the vote is
   given back only when neither a menu nor a load holds it. `loadWaived` (T-1550): the player chose a speed while a load held the
   vote - the loader presses its pause every frame of the load, and none of those presses casts the vote again until this load
   has ended; also set when the loading field could not be read (review fold MED-1: released once, no new vote until a readable 0).
   `loadField` (T-1550 fold): the loading field's last readable value - a lower one later means a load ended and a new one began
   between two frames, which ends a waiver like a readable 0. */
struct MenuPauseState { int menuSkipped; int buildSkipped; int voteHeld; int menuOpen; int loadHeld; int loadWaived; int loadField; };
/* T-1392 (owner decisions 1722 / 1723, the approved page): the world's MENUS AND BUILDING rule (key `menupause`), shown on GAME
   OPTIONS only under Slowest wins. Keep running (`run`): an open Esc menu or build mode pauses nobody, under every speed setting.
   Pause everyone (`pause`): under Slowest wins an open one is this player's pause vote (T-927's behaviour). An NPC conversation
   never pauses either way (T-1386). The two functions below take it as `menusPause`. */
const int kMenusKeepRunning = 0, kMenusPauseEveryone = 1;
const char* const kMenusPauseKey = "menupause";
/* THE ONE PLACE A WORLD WITH NO STORED MENUS AND BUILDING VALUE IS DECIDED (owner 1724 a, 2026-11-16): Keep running, for a new
   world and for a world already on Slowest wins alike. Every reader of a missing value (the game's OPTIONS map, GAME OPTIONS'
   row default) takes it from here. */
const int kMenusPauseAbsent = kMenusKeepRunning;
/* `run` -> kMenusKeepRunning, `pause` -> kMenusPauseEveryone, anything else (absent included) -> -1 */
int MenusPauseOfWire(const char* wire);
/* the value byte -> its wire word; "" for a byte no value has */
const char* MenusPauseWire(int v);
/* 1 = an open Esc menu or build mode is this player's pause vote: the world's GAME SPEED CONTROL is Slowest wins AND its MENUS
   AND BUILDING is Pause everyone. */
int MenuPauseVotes(int mode, int menusPause);
/* `linked` = this game is in a session (a host alone included); `inWorld` = a world is running here (the title
   screen is not one); `mode` = the world's GAME SPEED CONTROL (kTimeMode*); `menusPause` = its MENUS AND BUILDING
   (kMenus*). In a session, in a world: an opening call is skipped; build mode's entry while MenuPauseVotes is also this
   player's pause vote (one vote however many
   menus are open - the game menu's vote is cast by MenuPauseNoteGameMenu instead); a closing call is skipped when
   its opening call was, and build mode's exit gives the vote back when neither the game menu nor a load holds it (whatever
   the mode is by then). Anywhere else the call passes. A null state passes. */
int MenuPauseDecide(int site, int linked, int inWorld, int mode, int menusPause, MenuPauseState* st);
/* the game menu's own state after its show or hide ran (`open` = its panel is visible). Opened in a session, in a
   world, while MenuPauseVotes, with no vote standing: kMenuSkipVote (cast this player's pause vote). Closed (or shown
   outside a session) after a session open, with the vote standing and neither build mode nor a load holding it: kMenuSkipRestore
   (give the older choice back). Otherwise kMenuPass (nothing to do). Nothing here skips an engine call; the answers
   name only their vote half. A null state passes. */
int MenuPauseNoteGameMenu(int open, int linked, int inWorld, int mode, int menusPause, MenuPauseState* st);
/* the player chose a speed (a key, a button, a speed mod) while a menu's vote stood: that choice is theirs now, and
   closing the menu does not give back the older one */
void MenuPauseNotePress(MenuPauseState* st);
/* this game's world closed: its standing vote was reset with it, so nothing is owed back; and no menu mark outlives
   it - a world can close with a menu open by a road that never runs the menu's hide, and a mark left set would swallow
   the next session's vote give-back or skip a single-player unpause */
void MenuPauseNoteWorldClosed(MenuPauseState* st);

/* T-1550 (owner 1989, the approved page): the world's LOADING AREAS rule (key `loadpause`), shown on GAME OPTIONS only under
   Slowest wins, right under MENUS AND BUILDING. Keep running (`run`): the game's own area-loading pause stops only the loading
   player's game, as before. Pause everyone (`pause`): under Slowest wins that pause is this player's pause vote until the load
   has finished. The functions below take it as `loadPause`. */
const int kLoadKeepRunning = 0, kLoadPauseEveryone = 1;
const char* const kLoadPauseKey = "loadpause";
/* THE ONE PLACE A WORLD WITH NO STORED LOADING AREAS VALUE IS DECIDED (owner 1989): Keep running, for a new world and for every
   world with no saved value. Every reader of a missing value (the world server's rules, the game's OPTIONS map, GAME OPTIONS'
   row default) takes it from here. */
const int kLoadPauseAbsent = kLoadKeepRunning;
/* `run` -> kLoadKeepRunning, `pause` -> kLoadPauseEveryone, anything else (absent included) -> -1 */
int LoadPauseOfWire(const char* wire);
/* the value byte -> its wire word; "" for a byte no value has */
const char* LoadPauseWire(int v);
/* 1 = the game's own loading pause is this player's pause vote: GAME SPEED CONTROL is Slowest wins AND LOADING AREAS is Pause
   everyone */
int LoadPauseVotes(int mode, int loadPause);
/* the area loader's own pause press (its togglePause(true), recognised by its call site - row LoaderPauseRet). The press itself
   always reaches the engine (this game pauses as in single player); this names only the vote half. The loader presses it every
   frame while the ground near the camera is not ready, so a press with a load already holding (or waived by the player's own
   speed choice during this load) changes nothing. In a session, in a world, while LoadPauseVotes, with no load already holding
   and none waived: the load holds the vote (loadHeld), and kMenuSkipVote when no vote stood
   (cast this player's pause vote) or kMenuPass when a menu's vote already stood (it now stands for the load too). Otherwise
   kMenuPass. A null state passes. */
int LoadPauseNoteStart(int linked, int inWorld, int mode, int loadPause, MenuPauseState* st);
/* every frame. `field` = the zone manager's loading field (+0x1681D8: 0 not loading, 1..5 a load's steps), -1 = it could not be
   read. A readable 0, or a readable value below the last one (a new load began since the last frame), ends a waiver (loadWaived).
   An unreadable field releases a held vote once and sets the waiver, so the loader's next presses cast nothing until a readable 0
   (no vote flapping every frame). While a load holds the vote it is released when: the load ended (`field` 0 - the loader's
   part-way unpause is not an end), the field could not be read,
   the game left the session, or the rule no longer votes (GAME SPEED CONTROL or LOADING AREAS changed). Released with no menu
   holding the vote: kMenuSkipRestore (give back the player's earlier choice); with a menu holding it: kMenuPass (the menu's close
   gives it back). The world closing (`inWorld` 0) releases it with nothing owed back (the vote went with the world): kMenuPass.
   No load holding, or a null state: kMenuPass. No timer: a load that never ends leaves the vote to the disconnect and world-close
   roads, as single player would stay paused. */
int LoadPauseTick(int field, int linked, int inWorld, int mode, int loadPause, MenuPauseState* st);

/* T-1183 TEST-ONLY `timeskip <hours>` (owner decision 1494): the pure half of the lever. The jump itself is the join jump's
   write set (the engine's load-path clock restore 0x66D0C0, replicated by store.cpp ClockJoinSetPod), run on EACH game the
   line is sent to; the world server's clock then follows by its own bounded forward pull, and while it does each game is
   AHEAD of it, which ClockDecide never writes (kClockAheadNoWrite). So a skip is forward only, and the clock after it may be
   at most maxAheadHours ahead of the shared clock - under the world server's 24-hour pull refusal, past which the world's
   clock would stop following the games for the rest of the session. */
enum TimeSkipVerdict
{
    kSkipOk          = 0,
    kSkipBadHours    = 1,   /* hours not in (0, maxAheadHours] */
    kSkipNoClock     = 2,   /* this game's clock reads below 0 (no world) */
    kSkipJoinOwed    = 3,   /* this game has not taken the world's clock yet - its join jump would overwrite the skip */
    kSkipAheadBound  = 4    /* the clock after the skip would be more than maxAheadHours ahead of the shared clock */
};
const double kTimeSkipMaxAheadHours = 22.0;   /* the world server refuses to follow a game more than 24 in-game hours ahead */
/* localAbs = this game's clock (day*24 + hours into the day), sharedAbs = the shared clock now (< 0 = none known: nothing to
   stay in step with, the ahead test is skipped). On kSkipOk *targetAbs = localAbs + hours, split into *day and *hourOfDay
   (0 <= hourOfDay < 24). */
int TimeSkipDecide(double localAbs, double sharedAbs, int joinJumpOwed, double hours, double maxAheadHours,
                   double* targetAbs, int* day, float* hourOfDay);
const char* TimeSkipVerdictName(int v);

/* IS THIS GAME'S CLOCK THE WORLD'S CLOCK NOW? 1 = yes; 0 = no, or not known. Asked before a stored in-game date is called wrong:
   a game still on its save's clock would see good dates far ahead. clockThisLink: the world server sent its clock on the link that
   is up now; worldSeen: the clock pass has seen this world live (it arms the join jump then); joinJumpOwed: the jump onto the
   world's clock has not landed in this world yet; localAbs / sharedAbs: this game's clock and the world server's, in hours (below 0
   = not known). The two must also agree within kClockSameHours: a link that came back can be to another clock, and no jump follows
   it. No time is waited for anywhere: each term is a state. */
const double kClockSameHours = 1.0;
inline int ClockIsWorlds(int clockThisLink, int worldSeen, int joinJumpOwed, double localAbs, double sharedAbs)
{
    if (clockThisLink == 0 || worldSeen == 0 || joinJumpOwed != 0) return 0;
    if (!(localAbs >= 0.0) || !(sharedAbs >= 0.0)) return 0;
    const double gap = localAbs - sharedAbs;
    return (gap <= kClockSameHours && gap >= -kClockSameHours) ? 1 : 0;
}
/* CAN THIS STORED DATE NOT HAVE BEEN SET ON THE WORLD'S CLOCK? 1 = it can not: it lies farther ahead of now than anything writes such a
   date, so a game on a faster clock wrote it, and what waits for it would wait until the world gets there. The one rule for a shop's
   refill date, a trader's timer, a bar's last fill and the start of a sentence. farthestAhead: how far ahead of its own "now" a
   writer can put that date - 0 for a date that is always written as now; each caller says why its number is right.
   clockIsWorlds: ClockIsWorlds - 0 = nothing is said about any date.
   kClockDateSlackHours: two games may each differ from the world's clock by kClockSameHours, so a date another game wrote may lie
   that much farther ahead. */
const double kClockDateSlackHours = 2.0;
inline int DateNotOfThisClock(int clockIsWorlds, double date, double now, double farthestAhead)
{
    if (clockIsWorlds == 0 || !(now >= 0.0) || !(farthestAhead >= 0.0)) return 0;
    return (date > now + farthestAhead + kClockDateSlackHours) ? 1 : 0;
}

}   /* namespace coopclock */

#endif
