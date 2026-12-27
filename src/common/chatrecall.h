/* src/common/chatrecall.h - THE PLAYER'S OWN LAST SENT LINES: the up arrow in the chat's typing line brings them back, newest first,
 * the down arrow goes forward again and ends at what was being typed. The last kKeep lines of this session, in memory only.
 *
 * A LINE THAT MAY HOLD A PASSWORD IS NEVER KEPT: any line with "login" or "password" in it, and any slash line whose first word is
 * not a command this list knows (a mistyped /login is one). While such a line stands in the typing line the arrows do nothing, so
 * it is not kept as "what was being typed" either.
 *
 * Each chat line comes back with whom it was sent to (chatwire's TO), so a private message cannot go to everyone by an arrow and an Enter;
 * a command has nobody (kNobody: TO stays), and what was being typed comes back with the TO it had.
 *
 * Pure: no global, no OS call. C++03 (VS2010 v100).
 */
#ifndef COOP_COMMON_CHATRECALL_H
#define COOP_COMMON_CHATRECALL_H

#include <cstddef>
#include <string>
#include <vector>
#include "adminauth.h"   /* SlashLine, FirstWord */
#include "chatwire.h"    /* LowerAscii */

namespace chatrecall {

const size_t kKeep = 20;
const int kNobody = -1000;   /* no TO goes with this line */

/* `word` (lower case) anywhere in the line, any case; makes no copy of the line */
inline bool HasWord(const std::string& line, const char* word)
{
    for (size_t i = 0; i < line.size(); ++i)
    {
        size_t k = 0;
        while (word[k] != 0 && i + k < line.size() && chatwire::LowerAscii(line[i + k]) == word[k]) ++k;
        if (word[k] == 0) return true;
    }
    return false;
}
/* the commands that carry no password (admin.cpp AdminTyped, admincmd.h), by their first word in lower case */
inline const char* const* KnownCommands(size_t* n)
{
    static const char* const k[] = { "/help", "/logout", "/unstuck", "/where", "/medic", "/heal", "/restore", "/additem", "/bring", "/tp",
        "/goto", "/sethome", "/home", "/jail", "/revive", "/god", "/here", "/kick", "/ban", "/unban", "/stop" };
    *n = sizeof(k) / sizeof(k[0]);
    return k;
}
inline bool KnownCommand(const std::string& line)
{
    size_t n = 0;
    const char* const* k = KnownCommands(&n);
    const std::string w = adminauth::FirstWord(line);
    if (w == "/logout")   /* bare only: with more after it, it may be a slip for /login */
    {
        size_t a = line.size();
        while (a > 0 && adminauth::Space(line[a - 1])) --a;
        size_t b = 0;
        while (b < a && adminauth::Space(line[b])) ++b;
        return a - b == w.size();
    }
    for (size_t i = 0; i < n; ++i) if (w == k[i]) return true;
    return false;
}
/* a line being typed that may hold a password: it says login or password, or it is an unknown slash word with more after it */
inline bool Secret(const std::string& line)
{
    if (HasWord(line, "login") || HasWord(line, "password")) return true;
    if (!adminauth::SlashLine(line) || KnownCommand(line)) return false;
    size_t a = 0;
    while (a < line.size() && adminauth::Space(line[a])) ++a;
    while (a < line.size() && !adminauth::Space(line[a])) ++a;
    while (a < line.size() && adminauth::Space(line[a])) ++a;
    return a < line.size();
}
/* a sent line that is kept */
inline bool Keeps(const std::string& line)
{
    return !line.empty() && !Secret(line) && (!adminauth::SlashLine(line) || KnownCommand(line));
}

struct Recall
{
    std::vector<std::string> kept;   /* oldest first */
    std::vector<int> keptTo;         /* whom each was sent to */
    size_t back;                     /* 0 = the line being typed, 1 = the newest kept line, 2 = the one before it ... */
    std::string typing;              /* what was being typed when the first up arrow was pressed */
    int typingTo;
    Recall() : back(0), typingTo(kNobody) {}
    void Keep(const std::string& line, int to = kNobody)
    {
        if (!Keeps(line)) return;
        if (!kept.empty() && kept[kept.size() - 1] == line && keptTo[keptTo.size() - 1] == to) return;   /* the same line again: one entry */
        kept.push_back(line); keptTo.push_back(to);
        while (kept.size() > kKeep) { kept.erase(kept.begin()); keptTo.erase(keptTo.begin()); }
    }
    /* one arrow press (older: the up arrow) with `now` in the typing line and *to its TO: true = the line is to read *show and go to *to */
    bool Step(bool older, const std::string& now, std::string* show, int* to)
    {
        if (older)
        {
            if (back >= kept.size()) return false;
            if (back == 0) { if (Secret(now)) return false; typing = now; typingTo = *to; }
            ++back;
            Show(show, to);
            return true;
        }
        if (back == 0) return false;
        --back;
        if (back != 0) { Show(show, to); return true; }
        *show = typing;
        if (typingTo != kNobody) *to = typingTo;
        typing.clear();
        return true;
    }
    void Show(std::string* show, int* to) const
    {
        const size_t i = kept.size() - back;
        *show = kept[i];
        if (keptTo[i] != kNobody) *to = keptTo[i];
    }
    void End() { back = 0; typing.clear(); }              /* the box closed: the next up arrow starts at the newest line */
    void Clear() { kept.clear(); keptTo.clear(); End(); }                 /* the session is over */
};

}   /* namespace chatrecall */

#endif
