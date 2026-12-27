#ifndef SW_BLINDLINES_H
#define SW_BLINDLINES_H
#include <cstdio>
#include <string>
/* LOG ONLY: which events get a line, for the lines that name something the log did not show. Pure; tested offline (t1638_lines). */
namespace blindlines
{
/* 1 = this game's engine deleted a person who has no network number, and it is said: a character, whose row this game has not finished
   already, and not put away by an unload (the engine's flag, or its reason: unloadReason 1). */
inline int NoNumberDeleteSaid(unsigned int uid, int isCharacter, int rowFinished, int justUnloaded, int unloadReason)
{
    return (uid == 0 && isCharacter != 0 && rowFinished == 0 && justUnloaded == 0 && unloadReason == 0) ? 1 : 0;
}
/* 1 = a dialogue load pass gets its own line: the first of a world, or one that carried, dropped or left a mark. The others are counted. */
inline int LoadPassSaid(int firstOfWorld, long long carried, long long notThisWorld, long long leftOnLines)
{
    return (firstOfWorld != 0 || carried != 0 || notThisWorld != 0 || leftOnLines != 0) ? 1 : 0;
}
/* A copy that lay knocked out while its body was rebuilt, looked at every frame. pose: the engine's PoseState (0 / 1 standing, 2..4 lying),
   -1 not read. Said once when it stands while still knocked out; dropped when it woke or the time is over. */
const unsigned int kStandWatchMs = 300;
enum { kStandWait = 0, kStandSay = 1, kStandDrop = 2 };
inline int StandAfterRebuild(int pose, int ragdoll, int knockedOut, unsigned int ageMs)
{
    if (ageMs > kStandWatchMs) return kStandDrop;
    if (pose < 0) return kStandWait;
    if (knockedOut == 0) return kStandDrop;
    return (pose <= 1 && ragdoll == 0) ? kStandSay : kStandWait;
}
/* the bolts in one carried item: its uses left (an item with none readable is one bolt), times its stack */
inline int BoltRounds(int quantity, float uses)
{
    const int each = (uses >= 1.0f && uses <= 100000.0f) ? (int)uses : 1;
    return each * (quantity > 1 ? quantity : 1);
}
/* What is known of a group released to the engine, and nothing more. living 0 = members, none alive; else no members at all.
   wipeOut 1 = its wipe-out was decided; lost = its living people another game runs or was offered; unload 1 = the engine's own unload took
   members out of it; byMod 1 = this game's own removal emptied it. */
inline std::string ReleasedWhy(int living, int wipeOut, int lost, int unload, int byMod)
{
    std::string s = living == 0 ? "its people here are all dead" : "nobody is in it any more";
    char b[96];
    if (wipeOut != 0) s += ", its wipe-out was decided";
    if (lost > 0) { std::sprintf(b, ", %d living of it are run by another game or were offered to one", lost); s += b; }
    if (unload != 0) s += ", the engine's unload took members out"; if (byMod != 0) s += ", this mod took its people out";
    if (living != 0 && wipeOut == 0 && lost <= 0 && unload == 0 && byMod == 0) s += ", how they left was not noted";
    return s;
}
/* 1 = the destroy of a group is said as a kept group's: its kept mark is still set, or the mod kept it (its last answer, or the mark at its
   wake) and its record, here before the destroy, is gone after it. A kept group put away with its record staying is an ordinary unload. */
inline int KeptGroupSaid(int lastAnswer, int markAtWake, int markNow, int recordBefore, int recordAfter)
{
    if (markNow == 1) return 1;
    return ((lastAnswer == 1 || markAtWake == 1) && recordBefore != 0 && recordAfter == 0) ? 1 : 0;
}
/* The plain name of a line's kind, for its count line: the words LogKindKey (coop_log.h) keys it by - after the tag, up to the first digit,
   quote, '=' or '(' - without the field name a '=' ends and without a closing colon; at most 31 characters. */
inline std::string LineKindName(const char* text)
{
    if (text == 0) return "";
    const char* p = text;
    if (*p == '[') { while (*p != 0 && *p != ']') ++p; if (*p == ']') ++p; }
    while (*p == ' ') ++p;
    const char* e = p;
    while (*e != 0 && !(*e >= '0' && *e <= '9') && *e != '\'' && *e != '"' && *e != '=' && *e != '(') ++e;
    std::string s(p, (size_t)(e - p));
    if (*e == '=') { const size_t sp = s.find_last_of(' '); if (sp != std::string::npos) s.erase(sp); }
    if (s.size() > 31) { s.erase(31); const size_t sp = s.find_last_of(' '); if (sp != std::string::npos) s.erase(sp); }
    while (!s.empty() && (s[s.size() - 1] == ' ' || s[s.size() - 1] == ':' || s[s.size() - 1] == ',')) s.erase(s.size() - 1);
    return s;
}
}   /* namespace blindlines */
#endif
