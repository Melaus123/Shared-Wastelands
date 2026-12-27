// stancerule.h - THE STANCE BETWEEN TWO PLAYERS: each player's own choice, held apart from the one stance in effect.
//
// Each player chooses only their own stance towards another player: ally, neutral or hostile. The engine keeps one number for a
// pair that involves a player faction - the player faction's own lookup answers with the OTHER faction's entry towards the player -
// so an engine that is given only a choice acts on the other player's alone. The two choices are therefore combined into one
// stance IN EFFECT, the same on every game, which each game writes into the entries its own engine reads:
//   hostile if either player chose hostile, ally only if both chose ally, else neutral.
// Teams come first (a faction of players is one faction, its stance the founder's):
//   - two members of one team are allies; no stance applies between them;
//   - a member's side towards another player is its founder's choice (the member's own when this game has not heard the
//     founder's - the team's record keeps a member's own equal to the founder's);
//   - a side towards a team is hostile when the chooser is hostile towards ANY of its members, otherwise its choice towards the
//     team's founder, else the worst it chose towards a member.
// Levels are nametag::Level (kFriendly = ally, kNeutral, kHostile; kUnknown = no choice heard). A side nobody has heard of is
// unknown, and so is the pair's stance - unless the other side is hostile, which is enough on its own.
//
// Pure: no engine memory, no Windows; the offline suite runs the same code. C++03 (VS2010 v100).
#pragma once
#include "nametag.h"
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace stancerule {

typedef std::pair<int, int> Pair;       /* (chooser's slot, the slot chosen towards) */
typedef std::map<Pair, int> Choices;    /* -> level */
typedef std::map<int, int> Founders;    /* a slot in a team -> its team's founder (a founder -> itself) */

inline bool Known(int level) { return level >= nametag::kFriendly && level <= nametag::kHostile; }

/* THE STANCE IN EFFECT from the two sides */
inline int Combine(int a, int b)
{
    if (a == nametag::kHostile || b == nametag::kHostile) return nametag::kHostile;
    if (!Known(a) || !Known(b)) return nametag::kUnknown;
    return (a == nametag::kFriendly && b == nametag::kFriendly) ? nametag::kFriendly : nametag::kNeutral;
}

/* the relation value written for a stance in effect (the game's own lines: ally >= 50, enemy <= -30) */
inline float ValueOf(int level)
{
    return level == nametag::kFriendly ? 100.0f : level == nametag::kHostile ? -100.0f : 0.0f;
}

inline bool InTeam(const Founders& t, int s) { return t.find(s) != t.end(); }
inline int FounderOf(const Founders& t, int s)
{
    const Founders::const_iterator it = t.find(s);
    return it == t.end() ? s : it->second;
}
inline bool Teammates(const Founders& t, int a, int b) { return a != b && InTeam(t, a) && InTeam(t, b) && FounderOf(t, a) == FounderOf(t, b); }

/* the players of s's team (s alone when in none), the founder first */
inline std::vector<int> UnitOf(const Founders& t, int s)
{
    std::vector<int> u;
    if (!InTeam(t, s)) { u.push_back(s); return u; }
    const int f = FounderOf(t, s);
    u.push_back(f);
    for (Founders::const_iterator it = t.begin(); it != t.end(); ++it) if (it->second == f && it->first != f) u.push_back(it->first);
    return u;
}

inline int ChoiceOf(const Choices& c, int from, int to)
{
    const Choices::const_iterator it = c.find(std::make_pair(from, to));
    return (it == c.end() || !Known(it->second)) ? (int)nametag::kUnknown : it->second;
}

/* p's side towards one player m: its founder's choice, else its own */
inline int SpeakerChoice(const Choices& c, const Founders& t, int p, int m)
{
    const int sp = FounderOf(t, p);
    const int l = ChoiceOf(c, sp, m);
    return (Known(l) || sp == p) ? l : ChoiceOf(c, p, m);
}

/* the side p holds towards q's team (or towards q alone) */
inline int SideTowards(const Choices& c, const Founders& t, int p, int q)
{
    const std::vector<int> unit = UnitOf(t, q);
    int worst = nametag::kUnknown;
    for (size_t i = 0; i < unit.size(); ++i)
    {
        const int l = SpeakerChoice(c, t, p, unit[i]);
        if (l == nametag::kHostile) return nametag::kHostile;
        if (Known(l) && (!Known(worst) || l > worst)) worst = l;
    }
    const int towardsFounder = SpeakerChoice(c, t, p, unit[0]);
    return Known(towardsFounder) ? towardsFounder : worst;
}

/* the stance in effect between players p and q */
inline int Effective(const Choices& c, const Founders& t, int p, int q)
{
    if (p == q || Teammates(t, p, q)) return nametag::kFriendly;
    return Combine(SideTowards(c, t, p, q), SideTowards(c, t, q, p));
}

/* ---- WHERE IT IS WRITTEN ---- */

/* one entry of the engine's to set: `owner`'s faction towards `other`'s */
struct Write { int owner, other, level; };
/* Every entry between two players that this game's engine reads. slots: the players with a faction here, this game's own FIRST.
   For a pair with this game's player that is the other faction's entry towards the player and nothing else - the player's own
   entry is never read by its engine and stays the player's choice. For two other players each faction's own entry is read, so
   both are set. Returns the number of pairs whose stance is not known here (left as they are). */
inline int Plan(const Choices& c, const Founders& t, const std::vector<int>& slots, std::vector<Write>* out)
{
    out->clear();
    int unknown = 0;
    for (size_t i = 0; i < slots.size(); ++i)
        for (size_t j = i + 1; j < slots.size(); ++j)
        {
            const int eff = Effective(c, t, slots[i], slots[j]);
            if (!Known(eff)) { ++unknown; continue; }
            Write w; w.owner = slots[j]; w.other = slots[i]; w.level = eff;
            out->push_back(w);
            if (i == 0) continue;
            w.owner = slots[i]; w.other = slots[j];
            out->push_back(w);
        }
    return unknown;
}

/* one relation entry as the engine keeps it (flags: 1 the ally flag, 2 at war) */
struct Row { float relation, trust, trustNeg; unsigned flags; Row() : relation(0.0f), trust(0.0f), trustNeg(0.0f), flags(0u) {} };
inline int LevelOfRow(const Row& r) { return nametag::LevelOf(r.relation, (r.flags & 1u) != 0); }
/* The entry written for a stance in effect: its value, and no ally flag (the flag answers ally whatever the value). Trust and the
   at-war flag are the choosing player's own as heard (choice), so an engine move of them is put back too; no choice held: as they
   stand now. */
inline Row InEffectRow(int level, const Row* choice, const Row& now)
{
    Row r = choice != 0 ? *choice : now;
    r.relation = ValueOf(level);
    r.flags &= ~1u;
    return r;
}

/* ---- THE CHOICES HELD ---- */
/* Every other player's choice as this game knows it: heard from that player's game (Hear), or - before that - taken from the entry as
   it stands before a stance in effect is first written into it (Seed): the save's, or the engine's for a faction made since. So no
   entry holding a stance in effect is without its choice here. A save's entry between two players' factions is always the owner's
   choice: the choices are put into the entries for the time a save is written (SaveRow; relations.cpp RelationsSaveChoices). What was
   heard is the newer and stands over a save's; the choices of another world are dropped when the next world is loaded (`world` names
   the one they belong to, "" = not known). */
class Book
{
public:
    Book() : seeded_(false) {}
    void Hear(const std::string& world, int from, int to, const Row& r) { InWorld(world); held_[std::make_pair(from, to)] = r; }
    /* false: a choice is held already */
    bool Seed(const std::string& world, int from, int to, const Row& r)
    {
        InWorld(world);
        return held_.insert(std::make_pair(std::make_pair(from, to), r)).second;
    }
    void SeedDone(const std::string& world) { InWorld(world); seeded_ = true; }   /* every loaded world, one with no other player included */
    void WorldGone() { seeded_ = false; }   /* the next world loaded brings its save's entries */
    bool Seeded() const { return seeded_; }
    const Row* Held(int from, int to) const
    {
        const std::map<Pair, Row>::const_iterator it = held_.find(std::make_pair(from, to));
        return it == held_.end() ? 0 : &it->second;
    }
    void Levels(Choices* out) const
    {
        for (std::map<Pair, Row>::const_iterator it = held_.begin(); it != held_.end(); ++it) (*out)[it->first] = LevelOfRow(it->second);
    }
    size_t Size() const { return held_.size(); }
private:
    void InWorld(const std::string& world)
    {
        if (world.empty() || world == world_) return;
        if (!world_.empty() && !seeded_) held_.clear();   /* a running world whose folder is named anew keeps its choices */
        world_ = world;
    }
    std::map<Pair, Row> held_;
    std::string world_;
    bool seeded_;
};

/* the entry a save (or a record of it) carries for from -> to: the choice held; none held = the entry, which then still is the choice */
inline Row SaveRow(const Book& b, int from, int to, const Row& entry)
{
    const Row* held = b.Held(from, to);
    return held != 0 ? *held : entry;
}

/* the teams are not known (the world just loaded, or the link is down): a stance in effect that differs from the entry as it stands
   waits for the table, better or worse - the two may be teammates, or hostile only through a teammate. tableIn: this link's table has
   been received */
inline bool WaitsForTable(int now, int want, bool tableIn) { return !tableIn && Known(now) && Known(want) && want != now; }

}   /* namespace stancerule */
