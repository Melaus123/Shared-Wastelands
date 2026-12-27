#pragma once
#include <string>
#include <cstdlib>
#include <vector>
#include "boxrec.h"   /* BoxKeyParse: a record's key read for its height (KeyHeightOf) */
/* A building piece's placement input height. createBuilding's createPhysical 0x55FF50 puts a free-standing piece at the
   ENGINE'S ground under its (x,z) plus the y it is given, so the y a placement passes is a height above THAT ground (the
   engine's own town placement passes 0). The engine's ground is 0x9B2850 (row BuildingPlaceGround): the larger of
   getTerrainHeightFast 0x9B2420's height and 100.0 - not the terrain height itself (T-1372: a piece on terrain below 100
   was measured from the terrain and remade 100 - terrain higher each time). A standing piece's input height is its live y
   less the engine's ground at the same (x,z). Pure: no engine calls. */
namespace placeinput {

static const float kNoGround = -99.0f;   /* getTerrainHeightFast's "no terrain answered here" */
static const float kEngineGroundFloor = 100.0f;   /* 0x9B2850's floor (exe 1.0.65 0x1682250 / 1.0.68 0x1683250) - the tests' model only */

/* 0x9B2850's own rule, as its code runs it (comiss floor, terrain; ja -> floor): the floor when it is above the terrain
   height, else the terrain height (a NaN height passes through). The plugin calls the engine for it; this is the tests'
   statement of what that call answers. */
inline float EngineGroundOf(float terrain, float floor)
{
    return (floor > terrain) ? floor : terrain;
}

/* terrainRead: 1 = terrain holds getTerrainHeightFast's answer (anything else = not read). engineRead: 1 = engineGround holds
   0x9B2850's answer at the same (x,z). 1 = *inY set to liveY - engineGround; 0 = no input (*inY untouched): the terrain did
   not answer (-99 - 0x9B2850 would add 100 now, the real ground later), a call failed, or a value is NaN. */
inline int InputYFromLive(float liveY, int terrainRead, float terrain, int engineRead, float engineGround, float* inY)
{
    if (terrainRead != 1 || engineRead != 1) return 0;
    if (terrain == kNoGround) return 0;
    if (terrain != terrain || engineGround != engineGround || liveY != liveY) return 0;   /* NaN */
    *inY = liveY - engineGround;
    return 1;
}

/* T-1429 F1711: AN OUTDOOR CAMP PIECE'S INPUT HEIGHT. The camp pieces record holds a piece's full (live) height (camp.cpp
   CpPieceReadPod); createBuilding with no parent building puts the piece at the engine's ground under its (x,z) plus the y it is
   given (createPhysical 0x55FF50: decomp_55ff50:186, 205 - 0x9B2850 read, the input added), and the camp maker itself passes 0 for
   an outdoor piece (decomp_92f250:262-270). So the input is the recorded height less the engine's ground there (InputYFromLive's
   rule) and the piece stands at the recorded height. 1 = *inY that input; 0 = the ground was not read (no terrain answered, a call
   failed, a NaN): *inY = 0, the camp maker's own input (the piece stands on the ground there). */
inline int CampOutdoorInputY(float recordY, int terrainRead, float terrain, int engineRead, float engineGround, float* inY)
{
    if (InputYFromLive(recordY, terrainRead, terrain, engineRead, engineGround, inY) == 1) return 1;
    *inY = 0.0f;
    return 0;
}

/* T-1372 decisions 1691 + 1694: AN OLD PLACEMENT RECORD, CONVERTED ONLY WHEN IT WAS MEASURED THE OLD WAY. Builds before the fix stored
   SOME free-standing inputs as the live y less the TERRAIN height (getTerrainHeightFast 0x9B2420); createPhysical adds the engine's
   ground (0x9B2850 = the larger of the terrain and 100), so on terrain below 100 such an input lands (engineGround - terrain) too high.
   Other old inputs are the game's own (createBuilding's input: live y less the engine's ground) and must not be touched. Which one a
   record holds is read from its own key: the key's last number is the piece's live height x10 when the key was made (keyY). The old
   way gives ~ keyY - terrain, the game's own ~ keyY - engineGround; the input nearer the old way's is converted (inY - (engineGround -
   terrain)), any other kept. Both candidates within the key's precision (kKeyPrecision) of each other: it does not matter - kept.
   Every PLACE this build writes carries a mark ('measured the engine's way': buildwire.h kBuildGroundTag); a record judged here
   (converted or kept) is marked. *mark is the record's mark (0 / 1). hostEmpty 0 = furniture (host-local, no ground is added).
   Returns one of the kOld* values below. */
static const float kKeyPrecision = 0.1f;   /* a position key's tenths */
static const int kOldNothing = 0;      /* already marked (never a second judgement), or furniture (now marked) */
static const int kOldConverted = 1;    /* measured the old way: *inY converted, *mark set */
static const int kOldKept = 2;         /* the game's own input: *inY kept, *mark set */
static const int kOldTie = 3;          /* the two candidates within kKeyPrecision: *inY kept, *mark set */
static const int kOldNoKeyY = 4;       /* the key holds no readable height: *inY and *mark untouched - placed as it is, unconverted */
static const int kOldNoGround = -1;    /* no ground answered (or a NaN): *inY and *mark untouched - not placed now */
inline float AbsF(float v) { return v < 0.0f ? -v : v; }
inline int ConvertOldInput(int hostEmpty, unsigned char* mark, float* inY, int keyRead, float keyY, int terrainRead, float terrain, int engineRead, float engineGround)
{
    if (*mark != 0) return kOldNothing;
    if (hostEmpty == 0) { *mark = 1; return kOldNothing; }
    if (keyRead != 1 || keyY != keyY) return kOldNoKeyY;
    if (terrainRead != 1 || engineRead != 1 || terrain == kNoGround) return kOldNoGround;
    if (terrain != terrain || engineGround != engineGround || *inY != *inY) return kOldNoGround;   /* NaN */
    const float oldWay = keyY - terrain, gameOwn = keyY - engineGround;
    *mark = 1;
    if (AbsF(oldWay - gameOwn) < kKeyPrecision) return kOldTie;
    if (AbsF(*inY - oldWay) < AbsF(*inY - gameOwn)) { *inY = *inY - (engineGround - terrain); return kOldConverted; }
    return kOldKept;
}
/* a position key's height (sid@sx,sy@x10,z10,y10 - boxrec.h BoxKeyParse): 1 = *y set to y10 / 10; 0 = not a key, or no height in it */
inline int KeyHeightOf(const std::string& key, float* y)
{
    coopbrec::BoxKeyParts k;
    if (coopbrec::BoxKeyParse(key, &k) == 0 || k.haveY == 0) return 0;
    *y = (float)k.y10 / 10.0f;
    return 1;
}

/* ---- A PIECE MOUNTED ON A WALL (a turret, a light) ---- createPhysical 0x55FF50 adds the WALL's height to its input, not the ground's */
static const float kNoHeight = -1.0e9f;
/* A wall's mount that the engine counts above the ground floor makes the wall the piece's house as well (the turret preview's own step 0x4D2085), so
   being inside a wall says nothing by itself. 1 = the piece is on that wall and in no house: tied = the engine's tie answers (1), wall = the
   house is a wall, same = it is the building the piece is tied to, layout = a place among a house's furniture came with it (no wall's mount gives one) */
inline int OnWallNotInside(int tied, int wall, int same, int layout) { return (tied == 1 && wall != 0 && same != 0 && layout == 0) ? 1 : 0; }
inline float MountInputY(float liveY, float wallY) { return liveY - wallY; }
/* the input of a piece made without its wall, from its key's height. mounted: 1 = *inY is a height above a wall (always replaced); 0 = the
   record names no wall: replaced only when more than 1 off, which a free-standing piece's own input never is (key and input were read at
   one moment) - a mounted piece's record that did not name its wall. 1 = replaced, 0 = kept */
inline int UntiedInputY(int mounted, float keyY, float engineGround, float* inY)
{
    const float y = keyY - engineGround;
    if (keyY != keyY || engineGround != engineGround || (mounted == 0 && AbsF(*inY - y) <= 1.0f)) return 0;
    *inY = y;
    return 1;
}
/* 1 = both keys name the building at one spot, whatever its record: an upgrade changes a wall's record in place, so its key's first part
   changes and its place does not */
inline int SameSpot(const std::string& a, const std::string& b)
{
    coopbrec::BoxKeyParts x, y;
    if (coopbrec::BoxKeyParse(a, &x) == 0 || coopbrec::BoxKeyParse(b, &y) == 0 || x.haveY == 0 || y.haveY == 0 || x.sx != y.sx || x.sy != y.sy) return 0;
    return (std::labs(x.x10 - y.x10) <= 1 && std::labs(x.z10 - y.z10) <= 1 && std::labs(x.y10 - y.y10) <= 2) ? 1 : 0;
}
/* 1 = `other`, a building not removed, stands where the one at `gone` stood: that one was upgraded, whatever its removal says (an older version
   wrote every upgrade as a dismantle) */
inline int GoesOnAs(const std::string& gone, const std::string& other, int otherRemoved)
{
    return (otherRemoved == 0 && other != gone && SameSpot(gone, other) != 0) ? 1 : 0;
}
/* 1 = a building at a wall's spot is due to go, so nothing is mounted on it and nothing waits on it: it is dismantled, its removal is queued, or its
   key was taken down (its tombstone or its record says so) and no row of this world lives under that key (rowLives: a wall put back there) */
inline int WallLeaves(int dismantled, int removalQueued, int rowLives, int keyGone)
{
    return (dismantled != 0 || removalQueued != 0 || (rowLives == 0 && keyGone != 0)) ? 1 : 0;
}
/* 1 = a standing piece whose record names a wall is still owed its tie: it is tied to none (or to one that does not answer), or to one that is due to go.
   atHeight 0 = its body stands at another height than its key says: a copy an older version made too low, never tied there (MountBodyIs would take
   it for the record's piece from then on) - it is taken away and made again on the wall when its record is laid */
inline int MountOwed(int tied, int wallLeaves, int atHeight) { return (atHeight != 0 && (tied != 1 || wallLeaves != 0)) ? 1 : 0; }
/* 1 = the removal of an upgraded wall waits: pieces are still tied to it and the wall they go on to is being made here. At most kWallHoldMost looks,
   one a safe point: a make that does not come never keeps the old wall */
const int kWallHoldMost = 90;
inline int WallHolds(int tiedPieces, int coming, int looks) { return (tiedPieces > 0 && coming != 0 && looks < kWallHoldMost) ? 1 : 0; }
/* the wall a record names: kMwStands = the piece goes on it; kMwWait = asked again; kMwGone = it will not come. replaced = its removal mark
   says it was upgraded (the wall under its new key follows); laid = the area's records were applied here and the search was
   made (a cut-short or ambiguous one gives the same answer each time: it ends the wait too);
   coming = a make of a wall at that spot is under way here. Laid with none coming ends the wait, whatever a record or a row still says */
static const int kMwWait = 0, kMwStands = 1, kMwGone = 2;
inline int MountWallWord(int areaLoaded, int stands, int dismantled, int replaced, int takenDown, int laid, int coming)
{
    if (areaLoaded == 0) return kMwWait;
    if (stands != 0) return dismantled != 0 ? kMwWait : kMwStands;   /* a dismantled wall leaves the world with the next frame */
    if (takenDown != 0 && replaced == 0) return kMwGone;
    return (laid != 0 && coming == 0) ? kMwGone : kMwWait;
}
/* 1 = a body of the record's kind at its x and z is the record's piece: tied to the wall it names, or at the height it was given */
inline int MountBodyIs(int tied, float bodyY, float wantY) { return (tied != 0 || (wantY != kNoHeight && AbsF(bodyY - wantY) <= 1.0f)) ? 1 : 0; }
/* A mounted piece is looked for, and the search by key answered: no body at its x and z, one, or several and none at its height. A lone body
   is that answer whatever its height, so every body there has been judged by itself. foundOld: the search's one body is an old copy at a
   wrong height; piece: one of the bodies is the record's piece; old: how many old copies there are, failed: how many of them did not go;
   cut: the walk over the bodies was cut short */
const int kSpotNone = 0;
const int kSpotOne = 1;
const int kSpotMany = 2;
const int kMountKeep = 0;    /* the search's answer stands */
const int kMountTake = 1;    /* the piece itself is taken on */
const int kMountMake = 2;    /* nothing of it stands: made on its wall */
const int kMountAgain = 3;   /* nothing is made; looked at again later */
inline int MountSpotWord(int answer, int foundOld, int piece, int old, int failed, int cut)
{
    if (failed > 0) return kMountAgain;   /* the new one would stand beside the old */
    if (answer == kSpotOne && foundOld == 0) return kMountKeep;
    if (piece != 0) return kMountTake;
    if (cut != 0 && (old > 0 || answer == kSpotNone)) return kMountAgain;
    return (old > 0 || answer == kSpotNone) ? kMountMake : kMountKeep;
}
/* 1 = a restored piece's row moves to the key it was made with; never for a mounted piece that differs in height alone */
inline int RekeyMade(int mounted, int nearKey) { return (mounted != 0 && nearKey != 0) ? 0 : 1; }

/* ---- WHICH PIECE A ROW STANDS FOR after the engine moved an upgraded (or downgraded) wall's pieces ---- 0x54BD80 puts each piece on the free mount
   nearest to it and keeps the piece itself; a mount holds its piece's name only while that runs, so nothing in a piece says which mount is its.
   What a row's piece was just before is therefore the one sure tie. Without it a row is paired only where one answer is possible */
const int kMountNotSeen = -1;    /* the row's piece before the move is not known */
const int kMountSeenGone = -2;   /* it is known, and stands on the wall no more */
const int kMountUnsure = -1;     /* no piece: the row keeps its key */
struct MountRow
{
    std::string key, live, sid;   /* its name; the key its piece reads when that is another; its record */
    int stands;                   /* 0 = the row of a piece that was removed: it names nothing */
    int piece;                    /* the number of its piece among those on the wall now, or kMountNotSeen / kMountSeenGone */
    MountRow() : stands(0), piece(kMountNotSeen) {}
};
struct MountPiece { std::string key, sid; };
inline int SameMount(const std::string& a, const std::string& b)   /* one place on the map, at any height */
{
    coopbrec::BoxKeyParts x, y;
    if (coopbrec::BoxKeyParse(a, &x) == 0 || coopbrec::BoxKeyParse(b, &y) == 0 || x.sx != y.sx || x.sy != y.sy) return 0;
    return (std::labs(x.x10 - y.x10) <= 1 && std::labs(x.z10 - y.z10) <= 1) ? 1 : 0;
}
/* the number of row i's piece, or kMountUnsure. all: 1 = `pieces` holds every piece on the wall */
inline int MountPieceOf(const std::vector<MountRow>& rows, size_t i, const std::vector<MountPiece>& pieces, int all)
{
    const MountRow& r = rows[i];
    if (r.stands == 0 || r.piece == kMountSeenGone) return kMountUnsure;
    if (r.piece >= 0)
    {
        if (r.piece >= (int)pieces.size() || pieces[r.piece].sid != r.sid) return kMountUnsure;
        for (size_t j = 0; j < rows.size(); ++j) if (j != i && rows[j].stands != 0 && rows[j].piece == r.piece) return kMountUnsure;
        return r.piece;
    }
    if (all == 0) return kMountUnsure;
    std::vector<int> bodies;
    std::vector<size_t> like;
    for (size_t j = 0; j < pieces.size(); ++j) if (pieces[j].sid == r.sid) bodies.push_back((int)j);
    for (size_t j = 0; j < rows.size(); ++j) if (rows[j].stands != 0 && rows[j].piece != kMountSeenGone && rows[j].sid == r.sid) like.push_back(j);
    if (like.size() != bodies.size()) return kMountUnsure;
    if (bodies.size() == 1) return bodies[0];
    int mine = kMountUnsure;   /* several of one kind: only where every one stands at the place its row names, so none moved */
    std::vector<int> taken;
    for (size_t j = 0; j < like.size(); ++j)
    {
        const MountRow& q = rows[like[j]];
        int at = kMountUnsure;
        for (size_t n = 0; n < bodies.size(); ++n)
        {
            const std::string& k = pieces[bodies[n]].key;
            if (SameMount(q.key, k) == 0 && (q.live.empty() || SameMount(q.live, k) == 0)) continue;
            if (at != kMountUnsure) return kMountUnsure;
            at = bodies[n];
        }
        if (at == kMountUnsure) return kMountUnsure;
        for (size_t n = 0; n < taken.size(); ++n) if (taken[n] == at) return kMountUnsure;
        taken.push_back(at);
        if (like[j] == i) mine = at;
    }
    return mine;
}
/* a piece's row goes on under another key. held: the name of the standing row that names `to` already (empty: none) */
struct MountMove { std::string from, to, held; };
/* leaves the moves that may be written: none onto a key whose own row stays, no two onto one key. A row that itself moves away makes room */
inline void MountMovesTrim(std::vector<MountMove>* mv)
{
    for (;;)
    {
        std::vector<MountMove> keep;
        for (size_t i = 0; i < mv->size(); ++i)
        {
            const MountMove& a = (*mv)[i];
            int room = a.held.empty() ? 1 : 0, two = 0;
            for (size_t j = 0; j < mv->size(); ++j)
            {
                if ((*mv)[j].from == a.held) room = 1;
                if (j != i && ((*mv)[j].to == a.to || (*mv)[j].from == a.from)) two = 1;
            }
            if (room != 0 && two == 0) keep.push_back(a);
        }
        const bool done = keep.size() == mv->size();
        mv->swap(keep);
        if (done) return;
    }
}

}   /* namespace placeinput */
