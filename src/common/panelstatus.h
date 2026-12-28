/* src/common/panelstatus.h - U2: WHAT THE MULTIPLAYER PANEL SAYS ABOUT THE LINK, AS A PURE DECISION.
 *
 * U1's status area held ONE fixed paragraph, so there was nothing to get wrong and nothing to test.
 * U2's status area is the only place a player can see whether hosting started, whether the other game
 * answered, whether the world's notebook is up and which player number this game holds - and every one
 * of those sentences is a CHOICE over live readings.  design-ui-panel 3.3 writes that choice as four
 * ordered states.  It lives here rather than in ui.cpp for the reason 6a lesson 11 gives: a rule kept in
 * step by hand between the shipped code and its test drifts, so there is one implementation and the
 * offline suite sweeps it with the same compiler that builds the plugin.
 *
 * ONE CORRECTION OF RECORD AGAINST design-ui-panel 3.3.  Its state 2 is
 * "!SessionLinked() and role is client -> waiting for the host", which leaves a HOST that has started
 * listening and has nobody connected falling through to state 3 ("connected to the other game").
 * net::SessionLinked() is `g_transport != 0 && State() == LINK_UP` and enet_transport.cpp raises LINK_UP
 * only on an ENET_EVENT_TYPE_CONNECT (Read, enet_transport.cpp:168), so a host alone reads NOT linked.
 * The design's four states therefore tell a host who is waiting for a friend that it is connected to
 * them.  There are FIVE states here, and the extra one is the host's own wait.
 * The link these states read is now the WORLD SERVER's (PanelLinkFacts::worldLinked), every game's one door - there is no
 * session link any more - so a host reads "waiting" only until its own world server's link is up.
 *
 * NO LOCALE, ANYWHERE.  RE_Kenshi imbues a process-wide locale that inserts digit-group separators into
 * numbers (F030), and the panel prints a port and an attempt count.  PanelNum below is hand-rolled
 * decimal conversion: no stream, no printf, no locale to imbue and none to forget.
 *
 * C++03 (VS2010 v100): no auto, no nullptr, no range-for.  Header-only in the manner of panelfit.h.
 */
#pragma once

#include <string>
#include <vector>   /* mp4: the Hosting screen's adapters and players */
#include "relaybridge.h"   /* AddrPortForPlayer: a steam:<id> address shows without a port */
#include <map>      /* mp5: the Game options screen reads the world's options.txt rows */
#include <utility>
#include <cstdio>
#include "gpoptions.h"   /* mp5: the notebook's own gp.* / gt.* range check */
#include "diskformat.h"  /* the newer-format refusal words */
#include "resurrectfee.h" /* T-556: the resurrection options' keys and the price rule the fee explanation shows */
#include "panelfit.h"    /* kWorldDlgReset: which dialog the world dialog screen shows */
#include "spimport.h"    /* T-1096: the import options' keys and their greying rule */

namespace coopui {

/* The three roles.  These are the same three numbers as coop::RoleId and coopcfg::kCfgSingle/Host/Client;
   config.cpp already carries a compile-time assertion that those two agree, and ui.cpp carries one for
   these.  A pure header may not include either, which is exactly why the assertion is at the call site. */
const int kPanelRoleSingle = 0;
const int kPanelRoleHost   = 1;
const int kPanelRoleClient = 2;

/* THE FIVE STATES, in the order they are tested.  The first that matches wins. */
enum PanelLinkState
{
    kPanelNotConnected    = 0,   /* role=single: this game opens no link at all */
    kPanelHostWaiting     = 1,   /* hosting, nobody has connected yet */
    kPanelWaitingHost     = 2,   /* joining, the host has not answered yet */
    kPanelWaitingNotebook = 3,   /* the other game is connected, the world's notebook is not */
    kPanelConnected       = 4    /* both links up and the notebook has welcomed us */
};

/* THE NOTEBOOK PROCESS's own states (design-ui-panel 2.2: CreateProcess returning TRUE proves only that a
   process was created, so the positive proof is the WELCOME and the negative proof is the exit code). */
enum PanelNotebookState
{
    kNbNotOurs      = 0,   /* we did not start one - the player pointed us at one already running */
    kNbStarting     = 1,   /* started, still running, has not welcomed us yet */
    kNbRunning      = 2,   /* started, still running, and it has answered */
    kNbStoppedEarly = 3,   /* the process we started has exited */
    kNbNoExe        = 4,   /* SharedWastelandsServer.exe is not in the mod folder beside the plugin */
    kNbSpawnFailed  = 5    /* CreateProcess itself refused */
};

/* ------------------------------------------------------------------------------------------------
   NUMBER TO TEXT, WITH NO LOCALE INVOLVED AT ALL (F030).
   ------------------------------------------------------------------------------------------------ */
inline std::string PanelNum(long long v)
{
    char b[24];
    int i = 24;
    bool neg = (v < 0);
    /* -(-9223372036854775808) overflows a signed long long, so the negation is done in unsigned. */
    unsigned long long u = neg ? ((unsigned long long)(-(v + 1)) + 1ull) : (unsigned long long)v;
    if (u == 0ull) { b[--i] = '0'; }
    while (u != 0ull) { b[--i] = (char)('0' + (int)(u % 10ull)); u /= 10ull; }
    if (neg) b[--i] = '-';
    return std::string(b + i, (size_t)(24 - i));
}

/* An <address>:<port> for display.  Empty address or port 0 is "none" - the same shape config.cpp's own
   AddrText uses, so the panel and the log name an unset link the same way. */
inline std::string PanelAddrText(const std::string& addr, int port)
{
    if (addr.empty() || port == 0) return std::string("none");
    return relaybridge::AddrPortForPlayer(addr, (unsigned int)port);   /* a steam:<id> shows without the route's stand-in port */
}

/* ------------------------------------------------------------------------------------------------
   THE FACTS THE PANEL READS LIVE, AS A POD.  Every field is read at the moment the line is built and
   never cached (design-ui-panel 3.1): StoreWelcomedThisLink() "can still answer 1 for a link that has
   since dropped", so notebookUp is the AND of the welcome and the live link, computed by the caller.
   ------------------------------------------------------------------------------------------------ */
struct PanelLinkFacts
{
    int       role;              /* kPanelRoleSingle / Host / Client */
    int       worldLinked;       /* the world-server link is up right now, welcomed or not (StoreLinkIsUp()) - every game's one door */
    int       peers;             /* net::SessionPeerCount() */
    int       notebookUp;        /* StoreWelcomedThisLink() && StoreLinkIsUp() */
    long long dials;             /* ConfigDialCount() - the re-dials config.cpp has already made */
    long long dialCap;           /* ConfigDialCap() - read rather than repeated */
    int       mySlot;            /* StoreMySlot(), -1 = the notebook has not numbered us */
    long long worldKeyMismatch;  /* ConfigWorldKeyMismatches() */

    PanelLinkFacts()
        : role(kPanelRoleSingle), worldLinked(0), peers(0), notebookUp(0),
          dials(0), dialCap(60), mySlot(-1), worldKeyMismatch(0)
    {
    }
};

inline int PanelLinkStateOf(const PanelLinkFacts& f)
{
    if (f.role != kPanelRoleHost && f.role != kPanelRoleClient) return kPanelNotConnected;
    /* The world server is the one door: "waiting" until its link is up, "joining" while it is up and has not welcomed this game
       (the handshake, or its profile lobby), "connected" once it has. */
    if (f.worldLinked == 0)
        return (f.role == kPanelRoleHost) ? kPanelHostWaiting : kPanelWaitingHost;
    if (f.notebookUp == 0) return kPanelWaitingNotebook;
    return kPanelConnected;
}

/* mp1 (design-mpmenu1 section 7): a join whose tries have ALL gone unanswered. One test, used by the sentence below and by
   the Join screen's Try again button, so the words and the button cannot disagree. */
inline int PanelJoinGaveUp(const PanelLinkFacts& f)
{
    return (PanelLinkStateOf(f) == kPanelWaitingHost && f.dialCap > 0 && f.dials >= f.dialCap) ? 1 : 0;
}

/* For the [TITLE] verdict token: a state a run can grep for without parsing a sentence. */
inline const char* PanelLinkStateName(int state)
{
    switch (state)
    {
        case kPanelNotConnected:    return "notConnected";
        case kPanelHostWaiting:     return "hostWaiting";
        case kPanelWaitingHost:     return "waitingHost";
        case kPanelWaitingNotebook: return "waitingNotebook";
        case kPanelConnected:       return "connected";
        default:                    return "??";
    }
}

/* T-201 N1 (owner-approved wording, 2026-09-29) - THE PRESS: HOST / JOIN connect when pressed, and CANCEL or a failure
   disconnects with no restart. `mode` is 0 HOST, 1 JOIN. World and profile names are always in "double" quotes. */
const unsigned kPressHostStartMs = 60000u;   /* HOST: the profile / load step after the world answered (LoadStep); the press itself waits on kPressHostStallMs */
const unsigned kPressHostStallMs = 30000u;   /* T-1403 (owner 1755 a): HOST fails when the world server's start-up progress has not moved for this long
                                                (startprogress.h; the same as startprog::kStallMs) - no fixed total limit */
const unsigned kPressJoinWorldMs = 60000u;   /* JOIN: the host's world must answer within this after the host did */
inline std::string PressQuoted(const std::string& name) { return "\"" + name + "\""; }
/* T-290 - THE PASSWORD ON SCREEN.  HOST GAME's PASSWORD box (empty = no password).  PASSWORD
   REQUIRED, the screen a JOIN refused for its password shows in place of the CAN'T JOIN box, opens on kPwNeededLine and after a
   wrong password reads kPwWrongLine.  The other password and access-list refusals are CAN'T JOIN / CAN'T HOST boxes
   (PanelRefusalText).  Every sentence here is approved; kPwNeededLine, kPwFileBadText and kAccessFileBadText stay one constant
   each so each changes in one place (kPwNeededLine names no host: a joiner on the address route does not know the host's name
   before the WELCOME). */
const unsigned kPanelPwFieldMax = 64;   /* the most characters either PASSWORD box takes */
const char* const kPwNeededLine    = "This game needs a password.";
const char* const kPwWrongLine     = "Wrong password.";
const char* const kPwBlockedText   = "The host has blocked you from this world.";
const char* const kPwTooManyText   = "Too many wrong passwords. Joining is blocked for a minute.";
const char* const kPwFileBadText   = "Couldn't check the password.";
const char* const kPwNotOnListText = "This world only lets in players the host has added.";
const char* const kAccessFileBadText = "Couldn't check the host's player list.";
/* Which PASSWORD REQUIRED line a finished press shows in place of its box: 1 kPwNeededLine (the world needs a password, refusal 8),
   2 kPwWrongLine (the password was wrong, 9); 0 = the box as for any other refusal - and always for a HOST press.  `pressMode` is
   PressFacts::mode (0 HOST, 1 JOIN), `refusal` StoreRefusedReason() (-1 none). */
inline int PressPasswordAsk(int pressMode, int refusal)
{
    if (pressMode != 1) return 0;
    return refusal == 8 ? 1 : refusal == 9 ? 2 : 0;
}
inline const char* PressPasswordLine(int ask) { return ask == 2 ? kPwWrongLine : kPwNeededLine; }
/* A PASSWORD box's text as its MyGUI caption: MyGUI reads '#' as the start of a text tag, so a typed '#' is held as "##" (read back
   with coopbug::CaptionToPlain, src/common/bugreport.h). */
inline std::string PanelPwCaption(const std::string& plain)
{
    std::string out;
    for (size_t i = 0; i < plain.size(); ++i) { if (plain[i] == '#') out += '#'; out += plain[i]; }
    return out;
}
inline std::string PressStatusText(int mode, const std::string& world, const std::string& addr)
{
    return mode == 0 ? "Starting " + PressQuoted(world) + "..." : "Connecting to " + addr + "...";
}
inline const char* PressBoxTitle(int mode) { return mode == 0 ? "CAN'T HOST" : "CAN'T JOIN"; }
const char* const kPressHostLateText     = "The world didn't start in time.";
const char* const kPressJoinNoAnswerText = "The host isn't responding.";
const char* const kPressJoinLateText     = "The host's world didn't respond in time.";
/* What the player typed, as a box shows it: trimmed, control characters dropped, at most kPressTypedMax bytes (one unbroken word of
   that length fits the narrowest box: a longer one is cut with "...", never inside a UTF-8 character), '#' doubled for MyGUI. */
const size_t kPressTypedMax = 32;
inline std::string PressTypedShown(const std::string& typed)
{
    std::string t;
    for (size_t i = 0; i < typed.size(); ++i)
        if ((unsigned char)typed[i] >= 0x20 && typed[i] != 0x7F) t += typed[i];
    while (!t.empty() && t[0] == ' ') t.erase(0, 1);
    while (!t.empty() && t[t.size() - 1] == ' ') t.erase(t.size() - 1);
    if (t.size() > kPressTypedMax)
    {
        size_t cut = kPressTypedMax - 3;
        while (cut > 0 && ((unsigned char)t[cut] & 0xC0) == 0x80) --cut;
        t = t.substr(0, cut) + "...";
    }
    return PanelPwCaption(t);
}
/* CAN'T JOIN's words for a typed address that could not be looked up (owner 2252, word for word). */
inline std::string PressCantFindText(const std::string& typed)
{
    return "Can't find " + PressQuoted(PressTypedShown(typed)) + ". Check the IP address.";
}

/* THE SENTENCE.  `addr`/`port` are what this game is set up to reach: the LISTEN port for a host, the
   host's address for a client.  `timeMode` is TimeModeName() and may be null. */
inline std::string PanelStatusText(const PanelLinkFacts& f, const std::string& addr, int port,
                                   const char* timeMode)
{
    const int state = PanelLinkStateOf(f);
    std::string s;

    if (state == kPanelNotConnected)
    {
        return s;   /* T-201 N1: no idle line - nothing is online until HOST or JOIN is pressed */
    }

    if (state == kPanelHostWaiting)
    {
        s = "Hosting on port " + PanelNum((long long)port) + ". Waiting for players...";
    }
    else if (state == kPanelWaitingHost)
    {
        /* mp1 (design-mpmenu1 section 7): the Join screen's words. words1: "the host is hosting" matches the host's own lines
           ("Hosting on port N" above, PanelHostingText's "Hosting.") - change them together. */
        if (PanelJoinGaveUp(f) != 0)
        {
            s = kPressJoinNoAnswerText;   /* T-201 N1: the CAN'T JOIN box's words; TRY AGAIN is gone */
            return s;
        }
        s = "Connecting to " + PanelAddrText(addr, port) + "...";   /* T-201 N1: no attempt count */
    }
    else if (state == kPanelWaitingNotebook)
    {
        s = "Connected. Joining world...";
    }
    else
    {
        if (f.mySlot < 0)
            s = "Connected. Joining world...";
        else
            s = "Connected. You are player " + PanelNum((long long)(f.mySlot + 1)) + ".";
        /* U2-c (review-u2 L-1) - THE PEER COUNT REACHES A SENTENCE.  PanelLinkFacts::peers was filled
           from net::SessionPeerCount() on every status build and then read by nothing, which is a silent
           zero: a reading nobody can see is indistinguishable from a reading that is broken.  It is
           either used or removed, and it is worth using - it is the only place the player can see that
           the count of games matches what they expect. */
        if (f.peers == 1)
            s += " 1 other player connected.";
        else if (f.peers > 1)
            s += " " + PanelNum((long long)f.peers) + " other players connected.";
        /* mp1: the time mode is no longer said here - design-mpmenu1 section 1 lists it as jargon, and one of its values
           names the notebook. The `timemode` verb and the log still say it. */
        (void)timeMode;
    }

    if (f.worldKeyMismatch > 0)
        s += "\n\nWorld mismatch: you and the host have different worlds selected.";

    return s;
}

/* the world server's exit code for a start refused because its rules.txt could not be read (keeprun::kExitRulesUnreadable; the
   offline suite ties the two) */
const long kServerExitRulesUnreadable = 36;
/* The notebook process's own line, kept apart from the link's so a host reads two independent facts
   rather than one sentence that has to be true of both. */
inline std::string PanelNotebookText(int state, int port, long exitCode)
{
    switch (state)
    {
        case kNbStarting:
            return "Starting the world on port " + PanelNum((long long)port) + "...";
        case kNbRunning:
            return std::string();   /* words1 (wording audit 9): "running" is nothing the player can act on - no line */
        case kNbStoppedEarly:
            if (exitCode == swformat::kServerExitFormatRefused) return swformat::FormatHostRefusedText();   /* its folder was written by a newer build */
            if (exitCode == swformat::kServerExitSlotsShrunk)   /* slots.txt is shorter than its .1 backup: the world server will not start on it */
                return "Couldn't host: this world's player list is shorter than its backup."
                       " Starting could give characters to the wrong players. Nothing was changed.";
            if (exitCode == swformat::kServerExitWorldAside)    /* an unfinished import left the world folder missing */
                return "Couldn't host: moving this world here didn't finish."
                       " Starting now would replace it with an empty world. Nothing was changed.";
            if (exitCode == swformat::kServerExitWorldLocked)   /* the world's lock is held: another world server runs this world */
                return "Couldn't host: this world is already running on this computer (another Kenshi, or one left"
                       " from a crash).";
            if (exitCode == swformat::kServerExitSlotsUnreadable)   /* T-1280: its slots.txt is held by another program */
                return "The world couldn't start: its player list (slots.txt) couldn't be read. Close any program using it and try again.";
            if (exitCode == kServerExitRulesUnreadable)   /* T-1254 D (owner 1512 a): its rules.txt could not be read */
                return "The world couldn't start: rules.txt couldn't be read. Close any program using it and try again.";
            return "The world couldn't start (error " + PanelNum((long long)exitCode)
                 + "). Port " + PanelNum((long long)port) + " may be in use.";
        case kNbNoExe:
            return "A multiplayer file is missing.";
        case kNbSpawnFailed:
            return "The world couldn't start.";
        default:
            return std::string();
    }
}

/* mp1 (design-mpmenu1 section 7) - WHY THE SHARED WORLD SAID NO, in the Join screen's words. `reason` is
   coopstore::StoreRefuseReason (src/common/storelink.h: 0 versions, 1 no player id, 2 already in, 3 full, 4 lifetime
   full, 5 mods, 8-14 the password and the access list, 15 removed by an admin, 16 banned, 17 another mod version) - a pure header may not include it, so the offline suite ties the numbers. -1 = not refused. The mods
   sentence is store.cpp's own (it names what differs) and is passed in; empty falls back to the design's words.
   T-1578 (owner decisions 2095 / 2099): the mod-version sentence is store.cpp's too (StoreModVersionRefusal: storelink.h
   RefuseModVersionSentence - reason 17, or the protocol refusal 0 of a world server that names a different mod version), passed in as
   versionText and shown as it is under CAN'T JOIN; empty falls back to the version sentence. Under CAN'T HOST (hostMode 1) it is never
   shown - the version sentence is (review fold 2: the owner's sentence says "Could not join"). */
inline std::string PanelRefusalText(int reason, const std::string& modsText, int hostMode = 0, const std::string& versionText = std::string())   /* T-201 N1b: hostMode 1 = under CAN'T HOST */
{
    switch (reason)
    {
        case -1: return std::string();
        case 1:  return hostMode != 0 ? std::string("Couldn't host: your player ID couldn't be sent.")   /* T-201 N1b (owner 165) */
                                      : std::string("Couldn't join: your player ID couldn't be sent.");
        case 2:  return "You're already in this world from another Kenshi window.";
        case 3:  return "This world is full.";
        case 4:  return "This world has reached its player limit.";
        case 6:  return "You're already playing in this world from another Kenshi window.";   /* prof1: kRefuseSamePerson */
        case 100: return !modsText.empty() ? modsText
                       : hostMode != 0 ? std::string("Couldn't host: no profile is available.")   /* T-201 N1b (owner 165) */
                       : std::string("Couldn't join: no profile is available.");   /* prof1 fold: this game's own profile dead end; store.cpp's sentence */
        case 5:  return !modsText.empty() ? modsText
                      : std::string("This world only accepts players with its mods. Yours differ.");
        /* T-290: the password and the access list - the same sentence under CAN'T JOIN and CAN'T HOST.  A JOIN refused with 8 or 9
           shows PASSWORD REQUIRED instead (PressPasswordAsk); these two are its lines. */
        case 8:  return kPwNeededLine;
        case 9:  return kPwWrongLine;
        case 10: return kPwBlockedText;
        case 11: return kPwTooManyText;
        case 12: return kPwFileBadText;
        case 13: return kPwNotOnListText;
        case 14: return kAccessFileBadText;
        case 15: return "An admin removed you from the world.";   /* kRefuseKicked (mock-up t1159 screen 13) */
        case 16: return "You are banned from this world.";        /* kRefuseBanned: the JOIN status line too (screen 13) */
        case 0:
        case 17: if (hostMode == 0 && !versionText.empty()) return versionText;   /* T-1578 kRefuseModVersion / a protocol refusal naming another mod version: the owner's sentence with both versions (owner 2099), a join only; else on to the version sentence */
        default: return "Version mismatch: your mod version differs from the world's.";   /* words1b: host-neutral - the host's own game can see it too */
    }
}

/* the refusals PanelRefusalText says with the "Version mismatch" sentence: the protocol refusal (0) and every reason it does not name
   (T-1254 B1: a world running now whose world server answers so is an older version's, keeprun::OlderRunningMark) */
inline bool RefusalIsVersion(int reason)
{
    switch (reason)
    {
        case -1: case 1: case 2: case 3: case 4: case 5: case 6: case 8: case 9: case 10: case 11: case 12: case 13: case 14: case 15:
        case 16: case 100:
            return false;
        default:
            return true;
    }
}

/* T-201 N1 - THE PRESS IN PROGRESS, AS A PURE DECISION: still waiting, done, or failed with the box's words. */
enum { kPressWait = 0, kPressDone = 1, kPressFailed = 2 };
struct PressFacts
{
    int       mode;             /* 0 HOST, 1 JOIN */
    int       armed;            /* the title tick has opened the links since the press (ConfigArmGen moved) */
    int       nbState;          /* the world server process we started (kNb*) */
    long      nbExit;           /* its exit code when it stopped */
    int       nbPort;           /* its port */
    int       port;             /* HOST: the game port */
    int       worldLinked;      /* the world-server link is up right now, welcomed or not (StoreLinkIsUp()) */
    int       notebookUp;       /* the world has welcomed this game on a live link */
    long long dials, dialCap;   /* JOIN: re-dials made and the cap */
    int       lookupFailed;     /* JOIN: the press's FIRST dial could not look up the typed address (ConfigJoinLookupError); a re-dial's never counts */
    std::string typedAddr;      /* ... what the player typed; "" = a friend's game, nothing typed */
    int       refusal;          /* StoreRefusedReason(), -1 none */
    unsigned  elapsedMs;        /* since the press */
    unsigned  linkedMs;         /* JOIN: since the world-server link first came up after the press, 0 = not yet */
    unsigned  stillMs;          /* HOST (T-1403): since the world server's start-up progress last moved - since the press when none was read yet */
    int       wrongWorld;       /* a WELCOME was refused since the last leave (StoreWrongWorldRefusal): a kWrongWorld* kind, 0 = none */
    std::string openedWorld, theirWorld;   /* ... the world this game already opened, and the one the WELCOME named */
    std::string versionText;   /* T-1578: refusal 17's sentence (StoreModVersionRefusal), "" when the refusal is another */
    long      lobbyGen;         /* T552: the store link generation the world's profile LOBBY list arrived on (StoreLobbyAnswerGen), -1 none */
    long      linkGen;          /* T552: the store link's current generation (StoreLinkGen) - a lobby list counts only when the two agree */
    PressFacts() : mode(0), armed(0), nbState(kNbNotOurs), nbExit(0), nbPort(27016), port(7777),
                   worldLinked(0), notebookUp(0), dials(0), dialCap(60), lookupFailed(0), refusal(-1), elapsedMs(0), linkedMs(0), stillMs(0), wrongWorld(0),
                   lobbyGen(-1), linkGen(0) {}
};
/* T-201 N1 fold - config.cpp ConfigWorldSwitchRefused's sentence, word for word (already approved). */
inline std::string PressWrongWorldText(const std::string& opened, const std::string& wanted)
{
    (void)wanted;   /* the sentence names only the world already opened */
    return "This game already opened world \"" + opened + "\". Another world needs a restart.";
}
/* T-490 (owner, approved) - the world this game opened was deleted and made again under its name: the new one needs a restart. */
inline std::string PressRemadeWorldText(const std::string& world)
{
    return "This game already opened an earlier world named \"" + world + "\". The new one needs a restart.";
}
/* Why a WELCOME was refused (StoreWrongWorldRefusal): another world's name; the same name remade; this computer's copy of the world
   written by a newer build. */
enum WrongWorldKind { kWrongWorldNone = 0, kWrongWorldName = 1, kWrongWorldRemade = 2, kWrongWorldNewerFormat = 3 };
inline std::string PressWrongWorldBox(int kind, int mode, const std::string& opened, const std::string& theirs)
{
    if (kind == kWrongWorldRemade) return PressRemadeWorldText(theirs);
    if (kind == kWrongWorldNewerFormat) return mode == 0 ? swformat::FormatHostRefusedText() : swformat::FormatJoinRefusedText();
    return PressWrongWorldText(opened, theirs);
}
/* T-201 N1 fold (finding 1b) - A HOST PRESS ON THE WORLD THIS GAME ALREADY HOSTS, WITH THE SAME PORT, only shows HOSTING: no leave,
   no restart. hostedFolder empty = nothing hosted. The port field (trimmed by the caller) must read the hosted port's digits. */
inline bool PressSameHosted(const std::string& hostedFolder, const std::string& pickedFolder, const std::string& portField, int hostedPort)
{
    if (hostedFolder.empty() || hostedFolder != pickedFolder || hostedPort <= 0) return false;
    return portField == PanelNum((long long)hostedPort);
}
inline int PressVerdictOf(const PressFacts& f, const std::string& modsText, std::string* box)
{
    std::string b;
    /* T552: THE WORLD'S PROFILE LOBBY IS AN ANSWER. A game that has picked no profile is put in the lobby (the PROFILES list) and
       gets no WELCOME until it picks - and the pick comes after the press. So the lobby list on THIS link counts as the world
       having answered, exactly as a WELCOME does; a list from an older link generation never counts. */
    const int lobbyAnswered = (f.armed != 0 && f.lobbyGen >= 1 && f.lobbyGen == f.linkGen) ? 1 : 0;
    if (f.refusal >= 0) b = PanelRefusalText(f.refusal, modsText, f.mode == 0 ? 1 : 0, f.versionText);   /* T-201 N1b: a HOST press's refusal says host; T-1578: 17 says the versions */
    else if (f.armed != 0 && f.wrongWorld != 0) b = PressWrongWorldBox(f.wrongWorld, f.mode, f.openedWorld, f.theirWorld);   /* T-201 N1 fold: at once, not after 60 s */
    else if (f.mode == 0)
    {
        if (f.nbState == kNbNoExe || f.nbState == kNbSpawnFailed || f.nbState == kNbStoppedEarly)
            b = PanelNotebookText(f.nbState, f.nbPort, f.nbExit);
        else if (f.armed != 0 && (f.notebookUp != 0 || lobbyAnswered != 0)) return kPressDone;   /* T552: WELCOME or lobby */
        else if (f.stillMs >= kPressHostStallMs) b = kPressHostLateText;   /* T-1403 (owner 1755 a): no fixed total - its start-up progress stood still that long */
    }
    else
    {
        /* JOIN goes through the world server alone: done at its WELCOME or its profile lobby on a live link (T552). CAN'T JOIN at once
           when the press's first dial could not look up the typed address, or when neither came and every allowed dial went
           unanswered (config.cpp's title re-dial counts them); the late box when its link is up and neither came within kPressJoinWorldMs of the link first coming up. */
        if (f.armed != 0 && f.worldLinked != 0 && (f.notebookUp != 0 || lobbyAnswered != 0)) return kPressDone;
        if (f.armed != 0 && f.worldLinked == 0 && f.lookupFailed != 0 && !f.typedAddr.empty()) b = PressCantFindText(f.typedAddr);   /* at once: dialling again cannot find it */
        else if (f.armed != 0 && f.notebookUp == 0 && lobbyAnswered == 0 && f.dialCap > 0 && f.dials >= f.dialCap) b = kPressJoinNoAnswerText;
        else if (f.worldLinked != 0 && f.notebookUp == 0 && lobbyAnswered == 0 && f.linkedMs >= kPressJoinWorldMs) b = kPressJoinLateText;
    }
    if (b.empty()) return kPressWait;
    if (box) *box = b;
    return kPressFailed;
}

/* THE GIVE-UP SENTENCE.  words1 (owner wording audit 2026-09-27): it no longer shows the cap - a count of tries is
   nothing the player can act on; the log line beside the call prints it.  History, review-p8i-b's LOW: the shipped message
   hardcoded "5" beside a `kPanelFailStreakCap` that a later edit could move, so the number on screen and
   the number in the code were kept in step by hand. */
inline std::string PanelGiveUpMessage(long cap)
{
    (void)cap;
    return "The multiplayer menu couldn't open.";
}

/* mp3: WHEN A WORLD WAS LAST PLAYED, in words for the Host a game list.  lastUnix 0 = unknown; fresh = the folder holds
   nothing but its world.txt (made with New world, never hosted).  A clock that runs behind reads as "just now".
   ui2b: the words sit under the list's LAST PLAYED head, so they no longer repeat it ("3 days ago", "unknown"), as the
   profiles list's PanelProfilePlayedText reads.  Each wording covers ONE unbroken stretch of time (the offline suite sweeps
   it): the head sorts by a map from these words to a time (ui.cpp OnCoopWorldListLess). */
inline std::string PanelPlayedText(long long lastUnix, long long nowUnix, int fresh)
{
    if (fresh != 0) return "not played yet";
    if (lastUnix <= 0) return "unknown";
    long long d = nowUnix - lastUnix;
    if (d < 0) d = 0;
    const long long kDay = 86400;
    if (d < 120)        return "just now";
    if (d < 3600)       return PanelNum(d / 60) + " minutes ago";
    if (d < 7200)       return "an hour ago";
    if (d < kDay)       return PanelNum(d / 3600) + " hours ago";
    if (d < 2 * kDay)   return "yesterday";
    if (d < 14 * kDay)  return PanelNum(d / kDay) + " days ago";
    if (d < 60 * kDay)  return PanelNum(d / (7 * kDay)) + " weeks ago";
    if (d < 730 * kDay) return PanelNum(d / (30 * kDay)) + " months ago";
    return PanelNum(d / (365 * kDay)) + " years ago";
}

/* prof3 (design-mpmenu1 section 8) - THE YOUR PROFILES SCREEN, as pure decisions the offline suite sweeps.
   WHEN A PROFILE WAS LAST PLAYED, in words.  lastUnix is unix seconds (the world's helper stamps NowUnix() on each pick,
   coop-store/store_main.cpp), 0 = never played.  Whole 24-hour days since now, not calendar days: "today" is "within the
   last 24 hours".  A clock that runs behind reads as "today". */
inline std::string PanelProfilePlayedText(long long lastUnix, long long nowUnix)
{
    if (lastUnix <= 0) return "never";
    long long d = nowUnix - lastUnix;
    if (d < 0) d = 0;
    const long long days = d / 86400;
    if (days == 0)  return "today";
    if (days == 1)  return "yesterday";
    if (days < 60)  return PanelNum(days) + " days ago";
    if (days < 730) return PanelNum(days / 30) + " months ago";
    return PanelNum(days / 365) + " years ago";
}
/* One row of the list: "> " before the picked one, then the name, the faction and when it was last played. */
inline std::string PanelProfileRowText(int selected, const std::string& name, const std::string& faction, long long lastUnix, long long nowUnix)
{
    return std::string(selected ? "> " : "") + name + "   " + faction + "   " + PanelProfilePlayedText(lastUnix, nowUnix);
}
/* NEW PROFILE is allowed below the host's cap (cap 0 = no answer yet, never "at the cap"); at or over it the button is
   greyed and the screen says the design's line.  A cap lowered below what a player has deletes nothing (design-profiles1). */
inline int PanelProfileNewAllowed(unsigned have, unsigned cap) { return (cap == 0 || have < cap) ? 1 : 0; }
inline std::string PanelProfileCapLine(unsigned have, unsigned cap)
{
    if (PanelProfileNewAllowed(have, cap)) return std::string();
    return "Profile limit reached (" + PanelNum((long long)have) + " of " + PanelNum((long long)cap)
         + ").";
}

/* ------------------------------------------------------------------------------------------------
   mp4 (design-mpmenu1 section 6) - THE HOSTING SCREEN, as pure decisions the offline suite sweeps.
   ------------------------------------------------------------------------------------------------ */

/* Windows' adapter types (ipifcons.h IF_TYPE_ETHERNET_CSMACD / IF_TYPE_IEEE80211); net/homeaddr.cpp asserts both. */
const int kNicEthernet = 6;
const int kNicWifi     = 71;

/* Windows' adapter types that never carry the home network: loopback (IF_TYPE_SOFTWARE_LOOPBACK), IPv6-over-IPv4
   tunnels (IF_TYPE_TUNNEL) and PPP (IF_TYPE_PPP - Windows' own built-in VPN connections, under any name the user gave
   them, and a dial-up straight to the provider, which has no home router to ask); net/homeaddr.cpp asserts all three. */
const int kNicLoopback = 24;
const int kNicTunnel   = 131;
const int kNicPpp      = 23;

/* One network adapter as Windows lists it (GetAdaptersAddresses order). ipv4 holds a.b.c.d as (a<<24)|(b<<16)|(c<<8)|d.
   best: this is the adapter Windows sends internet traffic through (GetBestInterface towards a public address).
   vpn: its name or description marks it a VPN (PanelVpnKind). */
struct PanelNic
{
    int ifType, up, hasGateway, best, vpn;
    std::vector<unsigned long> ipv4;
    PanelNic() : ifType(0), up(0), hasGateway(0), best(0), vpn(0) {}
};

/* IS THIS ADAPTER A VPN?  name: the adapter's name as Windows shows it ("Radmin VPN", "Ethernet 2"); desc: its
   description (the driver's name, "Famatech Radmin VPN Ethernet Adapter").  Both are searched without case for the VPN
   programs players use for games and for the word "VPN".  Returns the program's display word ("Radmin", "Hamachi",
   "ZeroTier", "Tailscale", "WireGuard", "OpenVPN", ...; "VPN" for any other), or 0 when it is not a VPN.  A VPN adapter
   is never the home network: a router ask through it reaches no home router, and its address is no home address. */
inline const char* PanelVpnKind(const std::string& name, const std::string& desc)
{
    std::string t = name + " | " + desc;
    for (size_t i = 0; i < t.size(); ++i) if (t[i] >= 'A' && t[i] <= 'Z') t[i] = (char)(t[i] - 'A' + 'a');
    static const char* const marks[][2] = {
        { "radmin", "Radmin" }, { "hamachi", "Hamachi" }, { "zerotier", "ZeroTier" }, { "tailscale", "Tailscale" },
        { "wireguard", "WireGuard" }, { "wintun", "WireGuard" }, { "openvpn", "OpenVPN" }, { "tap-windows", "OpenVPN" },
        { "tap-win32", "OpenVPN" }, { "nordlynx", "NordVPN" }, { "softether", "SoftEther" }, { "pangp", "GlobalProtect" },
        { "anyconnect", "AnyConnect" }, { "cloudflare warp", "WARP" }, { "vpn", "VPN" } };
    for (size_t k = 0; k < sizeof(marks) / sizeof(marks[0]); ++k)
        if (t.find(marks[k][0]) != std::string::npos) return marks[k][1];
    return 0;
}

/* An address a friend on the same home network could reach: not nothing, not loopback (127.x), not "this network"
   (0.x), not multicast or reserved (224 and up), and not 169.254.x (Windows gives itself that when no router answered). */
inline int PanelIpv4Usable(unsigned long a)
{
    const unsigned long top = (a >> 24) & 0xFFul;
    if (top == 0 || top == 127 || top >= 224) return 0;
    if (((a >> 16) & 0xFFFFul) == 0xA9FEul) return 0;
    return 1;
}

inline std::string PanelIpv4Text(unsigned long a)
{
    return PanelNum((long long)((a >> 24) & 0xFFul)) + "." + PanelNum((long long)((a >> 16) & 0xFFul)) + "."
         + PanelNum((long long)((a >> 8) & 0xFFul)) + "." + PanelNum((long long)(a & 0xFFul));
}

/* Why the home adapter was picked (PanelPickHomeNic's *why). */
enum { kPickNone = 0, kPickBestRoute = 1, kPickGateway = 2, kPickAny = 3 };
inline const char* PanelPickWhyText(int why)
{
    switch (why)
    {
    case kPickBestRoute: return "the adapter Windows sends internet traffic through";
    case kPickGateway:   return "the first switched-on Ethernet or Wi-Fi adapter with a router (the adapter Windows sends internet traffic through is a VPN, has no usable address, or was not named)";
    case kPickAny:       return "the first switched-on Ethernet or Wi-Fi adapter (none has a router)";
    default:             return "none is switched on, Ethernet or Wi-Fi, not a VPN, with a usable IPv4 address";
    }
}

/* THE HOME NETWORK'S ADAPTER - the one LOCAL ADDRESS shows and the router is asked through.  Never an adapter that is
   down or a VPN, never loopback or a tunnel, and only a usable IPv4 address (PanelIpv4Usable) counts.  In order:
     1. the adapter Windows sends internet traffic through (best) - whatever its kind, since that is where the router is;
     2. the first Ethernet / Wi-Fi adapter that HAS A ROUTER (a default gateway) - the router tells the home network's
        adapter apart from a virtual one (Hyper-V, VirtualBox), which is Ethernet too but has none;
     3. the first Ethernet / Wi-Fi adapter.
   "" = none.  *pickedNic = the adapter's index, -1 = none.  *why (may be 0) = which step picked it (kPick*). */
inline std::string PanelPickHomeNic(const std::vector<PanelNic>& nics, int* pickedNic, int* why)
{
    if (pickedNic) *pickedNic = -1;
    if (why) *why = kPickNone;
    for (int pass = 0; pass < 3; ++pass)
    {
        for (size_t i = 0; i < nics.size(); ++i)
        {
            const PanelNic& n = nics[i];
            if (n.up == 0 || n.vpn != 0 || n.ifType == kNicLoopback || n.ifType == kNicTunnel || n.ifType == kNicPpp) continue;
            if (pass == 0 && n.best == 0) continue;
            if (pass > 0 && n.ifType != kNicEthernet && n.ifType != kNicWifi) continue;
            if (pass == 1 && n.hasGateway == 0) continue;
            for (size_t k = 0; k < n.ipv4.size(); ++k)
            {
                if (PanelIpv4Usable(n.ipv4[k]) == 0) continue;
                if (pickedNic) *pickedNic = (int)i;
                if (why) *why = (pass == 0) ? kPickBestRoute : (pass == 1 ? kPickGateway : kPickAny);
                return PanelIpv4Text(n.ipv4[k]);
            }
        }
    }
    return std::string();
}

inline std::string PanelPickHomeAddr(const std::vector<PanelNic>& nics, int* pickedNic)
{
    return PanelPickHomeNic(nics, pickedNic, 0);
}

/* T-631 (owner 570) - THE GAME VPN THIS COMPUTER IS ON, for HOSTING's RADMIN ADDRESS / HAMACHI ADDRESS row: friends on the
   same Radmin VPN or Hamachi network join on this computer's address there (players on a VPN typed the internet address
   because HOSTING did not show this one).  An adapter is Radmin VPN when its description (the driver's name, "Famatech
   Radmin VPN Ethernet Adapter") holds "Radmin VPN" or it has an address in 26.0.0.0/8 (the range Radmin VPN hands out);
   Hamachi when its description holds "Hamachi" ("LogMeIn Hamachi Virtual Ethernet Adapter") or it has an address in
   25.0.0.0/8 (Hamachi's).  Descriptions are read without case.  Only switched-on adapters and usable addresses
   (PanelIpv4Usable) count; an adapter named by its description comes before an address found by its range alone.  With
   both on this computer RADMIN is shown (the mock-up has one VPN row; Radmin is checked first).  The address is never
   logged - only the word (PanelGameVpnWord). */
enum { kGameVpnNone = 0, kGameVpnRadmin = 1, kGameVpnHamachi = 2 };
struct PanelVpnNic
{
    std::string desc;                  /* the adapter's description as Windows lists it */
    int up;                            /* 1 = switched on (Windows' IfOperStatusUp) */
    std::vector<unsigned long> ipv4;   /* a.b.c.d as (a<<24)|(b<<16)|(c<<8)|d, as PanelNic */
    PanelVpnNic() : up(0) {}
};
inline int PanelTextHasNoCase(const std::string& text, const char* lowerMark)
{
    std::string t = text;
    for (size_t i = 0; i < t.size(); ++i) if (t[i] >= 'A' && t[i] <= 'Z') t[i] = (char)(t[i] - 'A' + 'a');
    return t.find(lowerMark) != std::string::npos ? 1 : 0;
}
/* kGameVpn*; *ip (may be 0) = this computer's dotted address on it, "" with none. */
inline int PanelGameVpnFind(const std::vector<PanelVpnNic>& nics, std::string* ip)
{
    static const int kinds[2] = { kGameVpnRadmin, kGameVpnHamachi };
    static const char* const marks[2] = { "radmin vpn", "hamachi" };
    static const unsigned long tops[2] = { 26ul, 25ul };
    if (ip) ip->clear();
    for (int v = 0; v < 2; ++v)
        for (int pass = 0; pass < 2; ++pass)   /* 0: the description names the VPN; 1: an address in its range */
            for (size_t i = 0; i < nics.size(); ++i)
            {
                const PanelVpnNic& n = nics[i];
                if (n.up == 0) continue;
                if (pass == 0 && PanelTextHasNoCase(n.desc, marks[v]) == 0) continue;
                for (size_t k = 0; k < n.ipv4.size(); ++k)
                {
                    const unsigned long a = n.ipv4[k];
                    if (PanelIpv4Usable(a) == 0) continue;
                    if (pass == 1 && ((a >> 24) & 0xFFul) != tops[v]) continue;
                    if (ip) *ip = PanelIpv4Text(a);
                    return kinds[v];
                }
            }
    return kGameVpnNone;
}
/* The log's word ("vpn=radmin|hamachi|none") and the row's label (owner 570's mock-up). */
inline const char* PanelGameVpnWord(int kind)  { return kind == kGameVpnRadmin ? "radmin" : (kind == kGameVpnHamachi ? "hamachi" : "none"); }
inline const char* PanelGameVpnLabel(int kind) { return kind == kGameVpnRadmin ? "RADMIN ADDRESS" : (kind == kGameVpnHamachi ? "HAMACHI ADDRESS" : ""); }

/* What Copy puts on the clipboard: "192.168.1.20:7777", "" with no address. */
inline std::string PanelHostCopyText(const std::string& ip, int port)
{
    if (ip.empty()) return std::string();
    return ip + ":" + PanelNum((long long)port);
}

inline std::string PanelHomeAddrLine(const std::string& ip, int port)
{
    if (ip.empty()) return "Couldn't find your local IP address.";
    return PanelHostCopyText(ip, port);   /* ui5: the value only - LOCAL ADDRESS is its own label, level with it (no colon) */
}

/* THE INTERNET ADDRESS ROW on HOSTING (owner 439 / 452 / 454), under LOCAL ADDRESS, hidden until SHOW.  Where the address
   comes from: the home router first, asked when the window opens (upnp.cpp UpnpAddrAsk - nothing outside the home is
   contacted then); when the router gives none, the address-lookup websites (addrlookup.h, in their order), asked only when
   the player presses SHOW or COPY (upnp.cpp UpnpLookupAsk).  The port is the game port LOCAL ADDRESS shows (not secret).
   Kenshi's fonts carry no bullet glyph (data/gui/fonts/kenshi_fonts.xml: codes 32-126 and 8127-8217, U+2022 is 8226), so
   the mask is asterisks.
   The states: ASKING the router is being asked; FOUND an address (the router's or a website's); MISSING the router gave
   none and no website has been asked yet; LOOKING the websites are being asked; FAILED no website answered - SHOW and COPY
   stay greyed until the window is opened again; RACING a press came while the router was still being asked, so the
   websites are asked beside it and the first address wins (the router's when both are in hand at once) - a press never
   waits on the router longer than on the websites; ROUTERONLY the websites gave none while the router is still asked. */
enum PanelNetAddrState { kNetAddrAsking = 0, kNetAddrFound = 1, kNetAddrMissing = 2, kNetAddrLooking = 3, kNetAddrFailed = 4,
                         kNetAddrRacing = 5, kNetAddrRouterOnly = 6 };
/* A SHOW or COPY press waiting for an address (none = nothing waits). */
enum PanelNetPress { kNetPressNone = 0, kNetPressShow = 1, kNetPressCopy = 2 };
inline std::string PanelNetAddrMask(int port)
{
    return "***.***.***.***:" + PanelNum((long long)port);
}
/* An address is in hand: what SHOW shows and COPY copies. */
inline int PanelNetAddrHave(int state, const std::string& ip) { return (state == kNetAddrFound && !ip.empty()) ? 1 : 0; }
/* The row's value.  An address in hand: the mask, or ip:port once SHOW is pressed.  While the router is asked: the mask
   (the window opens hidden either way), or "Finding..." once a press waits on the answer.  The router gave none: the mask
   until a press.  The websites are asked: "Finding...".  None answered: "Couldn't find...". */
inline std::string PanelNetAddrLine(int state, const std::string& ip, int port, int shown, int pending)
{
    if (state == kNetAddrFound) return ip.empty() ? std::string("Couldn't find your internet address.")
                                                  : (shown != 0 ? PanelHostCopyText(ip, port) : PanelNetAddrMask(port));
    if (state == kNetAddrLooking || state == kNetAddrRacing || state == kNetAddrRouterOnly
        || (state == kNetAddrAsking && pending != kNetPressNone)) return "Finding your internet address...";
    if (state == kNetAddrAsking || state == kNetAddrMissing) return PanelNetAddrMask(port);
    return "Couldn't find your internet address.";
}
/* What one event does to the row: the state after it, the press still waiting, and what the caller does now - ask the
   websites (startLookup), show the address (showNow), flip SHOW / HIDE (toggleShown), copy the address (copyNow). */
struct PanelNetStep { int state; int pending; int startLookup; int showNow; int toggleShown; int copyNow; };
inline PanelNetStep PanelNetStepNone(int state, int pending)
{
    PanelNetStep s;
    s.state = state; s.pending = pending; s.startLookup = 0; s.showNow = 0; s.toggleShown = 0; s.copyNow = 0;
    return s;
}
/* An address arrived for the presses that waited on it: SHOW shows it, COPY copies it without showing it. */
inline PanelNetStep PanelNetFoundFor(int pending)
{
    PanelNetStep s = PanelNetStepNone(kNetAddrFound, kNetPressNone);
    if (pending == kNetPressShow) s.showNow = 1;
    if (pending == kNetPressCopy) s.copyNow = 1;
    return s;
}
/* SHOW or COPY pressed (press = kNetPressShow / kNetPressCopy).  With an address: SHOW flips SHOW / HIDE, COPY copies.
   While the router is asked: the websites are asked beside it (RACING) and the press waits for the first address.  The
   router gave none: the websites are asked and the press waits.  While anything is asked: the newest press waits.  None
   answered: nothing (the buttons are greyed). */
inline PanelNetStep PanelNetAddrPress(int state, int pending, int press)
{
    if (press != kNetPressShow && press != kNetPressCopy) return PanelNetStepNone(state, pending);
    if (state == kNetAddrFound)
    {
        PanelNetStep s = PanelNetStepNone(state, kNetPressNone);
        if (press == kNetPressShow) s.toggleShown = 1; else s.copyNow = 1;
        return s;
    }
    if (state == kNetAddrAsking)
    {
        PanelNetStep s = PanelNetStepNone(kNetAddrRacing, press);
        s.startLookup = 1;
        return s;
    }
    if (state == kNetAddrLooking || state == kNetAddrRacing || state == kNetAddrRouterOnly) return PanelNetStepNone(state, press);
    if (state == kNetAddrMissing)
    {
        PanelNetStep s = PanelNetStepNone(kNetAddrLooking, press);
        s.startLookup = 1;
        return s;
    }
    return PanelNetStepNone(state, pending);
}
/* The router answered (found 1 = an address).  Found: the waiting press is done (also while the websites are asked beside
   it - their later answer is then an old one).  None: with a press waiting the websites are asked; without one the row
   waits for a press; while they are already asked, the row waits for them; after they gave none, FAILED.  An answer in
   any other state is an old one and changes nothing. */
inline PanelNetStep PanelNetRouterAnswer(int state, int pending, int found)
{
    if (state == kNetAddrRacing || state == kNetAddrRouterOnly)
    {
        if (found != 0) return PanelNetFoundFor(pending);
        return PanelNetStepNone(state == kNetAddrRacing ? kNetAddrLooking : kNetAddrFailed, state == kNetAddrRacing ? pending : kNetPressNone);
    }
    if (state != kNetAddrAsking) return PanelNetStepNone(state, pending);
    if (found != 0) return PanelNetFoundFor(pending);
    if (pending == kNetPressNone) return PanelNetStepNone(kNetAddrMissing, kNetPressNone);
    PanelNetStep s = PanelNetStepNone(kNetAddrLooking, pending);
    s.startLookup = 1;
    return s;
}
/* The websites answered (found 1 = one gave a usable address).  None: FAILED, until the window opens again - or, while
   the router is still asked beside them, ROUTERONLY (its answer decides). */
inline PanelNetStep PanelNetLookupAnswer(int state, int pending, int found)
{
    if (state == kNetAddrRacing)
    {
        if (found != 0) return PanelNetFoundFor(pending);
        return PanelNetStepNone(kNetAddrRouterOnly, pending);
    }
    if (state != kNetAddrLooking) return PanelNetStepNone(state, pending);
    if (found != 0) return PanelNetFoundFor(pending);
    return PanelNetStepNone(kNetAddrFailed, kNetPressNone);
}
/* The row's value as shown: wrapped at word breaks to `perLine` characters (ui.cpp: the value width over kPanelTextCharW, the
   panel's own fallback character width), the same rule as NoticeLinesFor; a word longer than a line is never split. */
inline std::string PanelWrapText(const std::string& text, int perLine)
{
    if (perLine < 10) perLine = 10;
    std::string out;
    int col = 0;
    size_t i = 0;
    while (i < text.size())
    {
        size_t j = i;
        while (j < text.size() && text[j] != ' ') ++j;
        const int wl = (int)(j - i);
        if (col > 0 && col + 1 + wl > perLine) { out += "\n"; col = 0; }
        else if (col > 0) { out += " "; ++col; }
        out += text.substr(i, j - i);
        col += wl;
        i = j;
        while (i < text.size() && text[i] == ' ') ++i;
    }
    return out;
}
/* The row's height in half-rows for its wrapped value: one row for one line, two rows otherwise. */
inline int PanelNetAddrHalves(const std::string& wrapped) { return wrapped.find('\n') == std::string::npos ? 2 : 4; }
/* SHOW / COPY on the internet row are greyed only once no website answered (until the window opens again). */
inline int PanelNetAddrButtonsOn(int state) { return state != kNetAddrFailed ? 1 : 0; }
/* HIDE only while the address is on screen. */
inline std::string PanelNetAddrShowCaption(int state, const std::string& ip, int shown) { return (PanelNetAddrHave(state, ip) != 0 && shown != 0) ? "HIDE" : "SHOW"; }
/* What a COPY press says (the HOSTING status area).  netRow 0 = LOCAL ADDRESS, 1 = INTERNET ADDRESS; text = what was put on
   (or failed to reach) the clipboard.  A failed internet copy never prints the address - it may be hidden on screen. */
inline std::string PanelCopyNote(int netRow, int copied, const std::string& text)
{
    if (copied != 0) return "Address copied.";
    if (text.empty()) return "There is no address to copy.";
    if (netRow != 0) return "Couldn't copy.";
    return "Couldn't copy. Your address is " + text + ".";
}

/* a world's name in capitals for a title; a letter outside a-z stays as it is */
inline std::string PanelCapitals(const std::string& s)
{
    std::string o(s);
    for (size_t i = 0; i < o.size(); ++i) if (o[i] >= 'a' && o[i] <= 'z') o[i] = (char)(o[i] - 'a' + 'A');
    return o;
}
/* ui5 (panel-mockups.md) - ONE TITLE: the window's caption names the screen (no repeated first row).  hostMode 1 = this
   game hosts (the PROFILES title then names the world); hostWorld the hosted world, optWorld the one GAME OPTIONS edits or SAVES lists. */
inline std::string PanelScreenTitle(int screen, int profDlg, int hostMode, const std::string& hostWorld, const std::string& optWorld)
{
    if (screen == 7)
    {
        if (profDlg == 1) return "NEW PROFILE";
        if (profDlg == 2) return "DELETE PROFILE?";
        if (profDlg == kProfDlgImport) return spimport::kPickTitle;   /* T-1096 part 3 */
        return (hostMode != 0 && !hostWorld.empty()) ? "PROFILES: " + hostWorld : std::string("PROFILES");   /* NEW WORDING: was "PROFILES - " */
    }
    if (screen == 8) return "PASSWORD REQUIRED";   /* T-290 */
    if (screen == 9) return "INVITE FRIENDS";
    if (screen == kScreenSaves) return "SAVES OF " + PanelCapitals(optWorld);
    if (screen == 6) return "GAME OPTIONS: " + optWorld;
    if (screen == 5) return "HOSTING: " + hostWorld;
    if (screen == 4) return profDlg == kWorldDlgReset ? "RESET WORLD?" : profDlg == kWorldDlgStop ? "STOP WORLD?" : profDlg == kWorldDlgLoadSave ? "LOAD SAVE"
                          : profDlg == kWorldDlgDeleteSave ? "DELETE SAVE" : "DELETE WORLD?";
    if (screen == 3) return profDlg == kWorldDlgRename ? "RENAME WORLD" : "NEW WORLD";   /* T-1505: one dialog, two titles */
    if (screen == 2) return "JOIN GAME";
    if (screen == 1) return "HOST GAME";
    return "MULTIPLAYER";
}

/* ui5b (review LOW) - A TITLE LONGER THAN ITS WINDOW is cut with "..." - measured against an estimate of the caption font,
   kPanelTitleCharW px a capital, with the close button and the frame's ends kept clear.  winW <= 0 = not measured yet. */
const int kPanelTitleCharW = 9;
inline std::string PanelTitleFit(const std::string& title, int winW)
{
    if (winW <= 0) return title;
    const int fits = (winW - 64) / kPanelTitleCharW;
    if (fits < 4 || (int)title.size() <= fits) return title;
    return title.substr(0, (size_t)(fits - 3)) + "...";
}

/* ui5d (T485: the router help said "forward UDP ports 0 and 27016") - THE GAME PORT THE HOSTING SCREEN NAMES, never 0.
   livePort: the port this game hosts on (ui.cpp passes ConfigHostPort() only while it is set up to host - a joiner's is
   the FRIEND's port, and a game set up for neither has 0); fieldPort: the HOST GAME PORT box's value (0 = not a valid
   port); else kPanelDefaultGamePort - the value that box starts with (ui.cpp PanelDefaults) and that cfgtext.cpp
   CfgPortFieldOk's refusal names as the default. */
const int kPanelDefaultGamePort = 7777;
inline int PanelHostingPort(int livePort, int fieldPort)
{
    if (livePort > 0 && livePort <= 65535) return livePort;
    if (fieldPort > 0 && fieldPort <= 65535) return fieldPort;
    return kPanelDefaultGamePort;
}

/* The first line of the Hosting screen's status area.  isHost: this game is set up to host; nbState: this computer's
   shared-world program (kNb*). */
inline std::string PanelHostingText(int isHost, int nbState)
{
    if (isHost == 0) return "Not hosting.";
    if (nbState == kNbStoppedEarly || nbState == kNbNoExe || nbState == kNbSpawnFailed)
        return "The world couldn't start.";
    return "Hosting.";   /* words1b (owner 2026-09-27): the PLAYERS box says "Waiting for players..."; the joiner's give-up line says "the host is hosting" - change together */
}

/* ui1 (ui-polish-audit 3.3): the title-screen error box's title, chosen from its sentence - CAPITALS like Kenshi's own boxes.
   words1 (owner wording audit 2026-09-27): "Couldn't join" (PanelRefusalText 1 / 100) also reads CAN'T JOIN; the mods
   title is MOD MISMATCH, matched by ModRefusalText's "Mod mismatch:" start or any sentence naming "mods".
   T-246 (owner 200): the warning for a joiner let in with other mods (coopmods::ModWarnText) is MODS DON'T MATCH, keyed on its
   two starts ahead of that catch-all. */
/* PP3d (owner-approved 2026-09-27, exact text) - THE IDENTITY BOXES, shown on the title screen instead of HOST / JOIN while the
   player's identity is unusable (coopdata::IdentitySessionOnlyKindOf: 1 UNREADABLE, 2 DAMAGED). */
const char* const kIdBox1Title    = "CAN'T START MULTIPLAYER";
const char* const kIdBox1Text     = "Kenshi couldn't read your multiplayer data. Another program (such as antivirus or a backup tool)"
                                    " may be using it.";
const char* const kIdBox1Ok       = "OK";
const char* const kIdBox2Title    = "MULTIPLAYER DATA DAMAGED";
const char* const kIdBox2Text     = "Your multiplayer data is damaged and couldn't be recovered. You can continue as a new player,"
                                    " but worlds you've played before won't recognise your characters.";
const char* const kIdBox2Cancel   = "CANCEL";
const char* const kIdBox2Continue = "CONTINUE AS NEW PLAYER";
inline const char* IdBoxTitle(int kind) { return kind == 2 ? kIdBox2Title : kIdBox1Title; }
inline const char* IdBoxText(int kind)  { return kind == 2 ? kIdBox2Text : kIdBox1Text; }
inline int IdBoxButtons(int kind)       { return kind == 2 ? 2 : 1; }
/* The box's first button: OK (kind 1) or CANCEL (kind 2) - both only close it. The second (kind 2 only) is CONTINUE AS NEW PLAYER. */
inline const char* IdBoxDismissCaption(int kind) { return kind == 2 ? kIdBox2Cancel : kIdBox1Ok; }

/* T-201 N1b (owner 166): the name-taken box (NameTakenText) - its OK returns to JOIN GAME with the PLAYER NAME box selected. */
inline bool NoticeIsNameTaken(const std::string& text)
{ return text.compare(0, 10, "The name \"") == 0 && text.find("\" is already taken in this world.") != std::string::npos; }
inline std::string NoticeTitle(const std::string& text)
{
    if (text.compare(0, 18, "You could not load") == 0) return "CAN'T LOAD";
    if (text.compare(0, 18, "You could not join") == 0) return "CAN'T JOIN";
    if (text.compare(0, 13, "Couldn't join") == 0) return "CAN'T JOIN";
    /* ui5 (panel-mockups.md section 10): two texts that stop a join but carry neither start take CAN'T JOIN by name - the
       name-taken box (PP6b builds its check) and this game's own unreadable mod list (modlist.h ModUnreadableText). */
    if (NoticeIsNameTaken(text)) return "CAN'T JOIN";   /* T-201 N1: double quotes; N1b: one test */   /* T-201 N1: double quotes */
    if (text.compare(0, 41, "Your game couldn't read its own mod list,") == 0) return "CAN'T JOIN";
    /* ui5b: the two profile-save texts that stop a load (kSaveNotHereText, kSaveNoBackupText below) take CAN'T LOAD by name. */
    { const std::string gone("This profile's save couldn't be found on this computer."); if (text.compare(0, gone.size(), gone) == 0) return "CAN'T LOAD"; }   /* T-201 PP6' (owner 176 B) */
    /* T-201 PP6' (owner 176 A, C, D): the one press's boxes (LoadFail names the title too). */
    if (text.compare(0, 24, "Couldn't load your game.") == 0) return "CAN'T LOAD";
    if (text.compare(0, 51, "The connection to the world was lost while loading.") == 0) return "CAN'T LOAD";
    if (text.compare(0, 14, "Couldn't host:") == 0) return "CAN'T HOST";
    if (text.compare(0, 29, "Couldn't delete that profile.") == 0) return "CAN'T DELETE";   /* T-220 (owner 180) */
    if (text.compare(0, 54, "This profile's save is damaged and there is no backup.") == 0) return "CAN'T LOAD";
    /* T-201 PP5 fold (H1): a load refused while a profile's folder is decided (coopprof::kLoadAutoText) is a CAN'T LOAD too. */
    { const std::string autoLoad("In multiplayer your game loads automatically."); if (text.compare(0, autoLoad.size(), autoLoad) == 0) return "CAN'T LOAD"; }
    std::string low(text);
    for (size_t i = 0; i < low.size(); ++i) if (low[i] >= 'A' && low[i] <= 'Z') low[i] = (char)(low[i] - 'A' + 'a');
    { const std::string w1("Your mods don't match the world's"), w2("Your mods are the same as the world's"), w3("This world only accepts players whose mods match"), w4("This world only accepts players with its mods"),
                      w5("Your Kenshi's own files are changed: "), w6("This world uses changed Kenshi files: ");   /* T-246 (owner 200): coopmods::ModWarnText; T-247: the world's, and the Rejected box */
      if (text.compare(0, w1.size(), w1) == 0 || text.compare(0, w2.size(), w2) == 0 || text.compare(0, w3.size(), w3) == 0
          || text.compare(0, w4.size(), w4) == 0 || text.compare(0, w5.size(), w5) == 0 || text.compare(0, w6.size(), w6) == 0) return "MODS DON'T MATCH"; }   /* T-1631: w4 the Rejected box's shortened words */
    if (low.compare(0, 12, "mod mismatch") == 0 || low.find("mods") != std::string::npos) return "MOD MISMATCH";   /* the refusal's words (T-247 path) */
    return "MULTIPLAYER";
}

/* ui5 - THE ERROR / IDENTITY BOX AS TALL AS ITS TEXT (panel-mockups.md sections 10-11).  ui7: the box is built at this
   ESTIMATE (a line kNoticeLineH high, a character kNoticeCharW wide) and then re-fitted to its MEASURED text (ui.cpp
   BoxFitToText: MyGUI's wrapped text size and line height, NoticeClientHFor / NoticeLayoutFor below); the estimate stays
   only as the fallback when MyGUI reports 0 (counted).  NoticeLinesFor wraps at spaces as the word-wrapped box does. */
const int kNoticeCharW = 9;   /* ui5b: was 8 - the fallback's character width (ui7: the real text is measured) */
const int kNoticeLineH = 18;   /* ui6: was 20 - the panel's own 18 px line (panelfit.h kPanelTextLinePx); ui7: the fallback's line only */
inline int NoticeLinesFor(const std::string& text, int perLine)
{
    if (perLine < 10) perLine = 10;
    int lines = 1, col = 0;
    size_t i = 0;
    while (i < text.size())
    {
        if (text[i] == '\n') { ++lines; col = 0; ++i; continue; }
        size_t j = i;
        while (j < text.size() && text[j] != ' ' && text[j] != '\n') ++j;
        const int wl = (int)(j - i);
        if (col > 0 && col + 1 + wl > perLine) { ++lines; col = 0; }
        col += (col > 0 ? 1 : 0) + wl;
        while (col > perLine) { ++lines; col -= perLine; }
        i = j;
        while (i < text.size() && text[i] == ' ') ++i;
    }
    return lines;
}
/* ui6 (panel-mockups.md sections 10-11) - THE BOX'S INSIDE, one rule for the error box, both identity boxes and the boxes that copy
   their recipe (FACTION INVITATION, REPORT A BUG's): the text, the button row, and padding.  T-1631 (owner 2156 / 2160, the
   tight-menus page: "only the buttons and gaps change"): the button row is a panel row - 2.25 of the font's lines
   (coopui::PanelRowHOfLine) - and the text, its gap to the buttons and the padding above and below use the panel's SMALL gap
   (coopui::PanelGapOf of that row), the text and its button being one group.  `lineH` is the MEASURED line height (ui.cpp
   BoxFitToText); 0 or less = kNoticeLineH, the fallback.  The frame is Kenshi_WindowCX's 45 (read in panelfit.h; Kenshi_WindowC's
   own was not read - Inferred alike). */
const int kNoticeFramePx = 45;
const int kNoticeSparePx = 9;    /* review-ui6 #2: the 9 px wrap guard of the FALLBACK estimate (ui7: a measured box needs none) */
inline int NoticeBtnHOf(int lineH) { return PanelRowHOfLine(lineH > 0 ? lineH : kNoticeLineH); }
inline int NoticeGapOf(int lineH)  { return PanelGapOf(NoticeBtnHOf(lineH)); }
struct NoticeLayout { int textY, textH, btnY, btnH; };
/* For a client area `clientH` tall (the Window's client, not the whole box). A box cut short by a small screen shrinks its
   text area first, to one line. */
inline NoticeLayout NoticeLayoutFor(int clientH, int lineH)
{
    if (lineH <= 0) lineH = kNoticeLineH;
    const int gap = NoticeGapOf(lineH);
    NoticeLayout lay;
    lay.btnH  = NoticeBtnHOf(lineH);
    lay.textY = gap;
    lay.btnY  = clientH - gap - lay.btnH;
    if (lay.btnY < lay.textY) lay.btnY = lay.textY;
    lay.textH = lay.btnY - gap - lay.textY;
    if (lay.textH < lineH) lay.textH = lineH;
    return lay;
}
inline NoticeLayout NoticeLayoutIn(int clientH) { return NoticeLayoutFor(clientH, kNoticeLineH); }   /* the fallback's line */
/* ui7 - THE CLIENT HEIGHT FOR A MEASURED TEXT: the gap, the text area (`textH` = MyGUI's wrapped text height plus the edit box's
   skin inset; at least one line), the gap, the button row, the gap.  No wrap guard: nothing here is estimated.  The builders add
   the window's own frame (measured: the box's height minus its client's). */
inline int NoticeClientHFor(int textH, int lineH)
{
    if (lineH <= 0) lineH = kNoticeLineH;
    if (textH < lineH) textH = lineH;
    return NoticeGapOf(lineH) * 3 + textH + NoticeBtnHOf(lineH);
}
/* The whole box for a window `boxW` wide: frame, and the client above for the text's estimated lines (plus the wrap guard).
   ui7: the box is BUILT at this estimate and re-fitted to its measured text (it stays so only when the measurement fails). */
inline int NoticeBoxH(const std::string& text, int boxW)
{
    const int lines = NoticeLinesFor(text, (boxW - 6 - 16) / kNoticeCharW);
    return kNoticeFramePx + NoticeClientHFor(lines * kNoticeLineH + kNoticeSparePx, kNoticeLineH);
}

/* ui6 (decision 42) - THE FOUR STRIPS THAT BLOCK THE TITLE MENU AROUND A BOX.  A parent pw x ph and the box's rectangle
   (l t w h, clamped into the parent); out[4*i .. 4*i+3] = left, top, width, height of the top, bottom, left and right
   strip.  With the box's rectangle they tile the parent exactly once, and none covers any pixel of the box (the offline
   suite sweeps both), so no pick order can hand a strip a click meant for the box.  A strip may be empty (width or height
   0); the return value is how many are not. */
inline int BoxBlockStrips(int pw, int ph, int l, int t, int w, int h, int* out)
{
    if (pw < 0) pw = 0;
    if (ph < 0) ph = 0;
    int x0 = l, y0 = t, x1 = l + w, y1 = t + h;
    if (x0 < 0) x0 = 0;
    if (x0 > pw) x0 = pw;
    if (y0 < 0) y0 = 0;
    if (y0 > ph) y0 = ph;
    if (x1 < x0) x1 = x0;
    if (x1 > pw) x1 = pw;
    if (y1 < y0) y1 = y0;
    if (y1 > ph) y1 = ph;
    out[0]  = 0;  out[1]  = 0;  out[2]  = pw;      out[3]  = y0;        /* top: the full width above the box */
    out[4]  = 0;  out[5]  = y1; out[6]  = pw;      out[7]  = ph - y1;   /* bottom: the full width below it */
    out[8]  = 0;  out[9]  = y0; out[10] = x0;      out[11] = y1 - y0;   /* left of it, its own height */
    out[12] = x1; out[13] = y0; out[14] = pw - x1; out[15] = y1 - y0;   /* right of it, its own height */
    int n = 0;
    for (int i = 0; i < 4; ++i) if (out[4 * i + 2] > 0 && out[4 * i + 3] > 0) ++n;
    return n;
}

/* ui5 - APPROVED TEXTS FOR THE EFFORTS THAT BUILD THEIR MECHANICS (panel-mockups.md, owner-approved 2026-09-27).  Kept here
   so those efforts use these exact words; NOTHING in this effort shows them yet. */
/* PP6b - the name-taken box (title CAN'T JOIN by NoticeTitle). */
inline std::string NameTakenText(const std::string& name)
{ return "The name \"" + name + "\" is already taken in this world."; }   /* T-201 N1: double quotes */
/* T-368 (owner 270 a, exact words): the box about this player's faction name, shown in the game world in Kenshi's own message box with
   Kenshi's own "Faction Name" title and one OK. Back = a rename another player made at the same moment won the name. (A load whose name
   another player uses is said on the message line since T-717: FactionMovedLineText.) */
const char* const kFactionBoxTitle = "Faction Name";
inline std::string FactionBackText(const std::string& asked, const std::string& old)
{ return "Your faction name \"" + asked + "\" is already taken in this world, so it was changed back to \"" + old + "\"."; }
/* T-717, case B (owner 677 A, exact words): a load whose faction name another player of this world holds is said on Kenshi's message
   line, not in a box. old = the name the save loaded with, now = the name the world gave. Shown escaped (playerstab::EscapeHash). */
inline std::string FactionMovedLineText(const std::string& old, const std::string& now)
{ return "The faction name \"" + old + "\" is already taken in this world. Your faction is now called \"" + now + "\"."; }
/* PP6 - after PLAY on PROFILES: a played profile loads, a never-played one opens Kenshi's NEW GAME. */
inline std::string ProfLoadingText(const std::string& name)     { return "Loading \"" + name + "\"..."; }   /* T-201 N1: double quotes */
const char* const kImportMovingText = "Importing from single player...";   /* T-1096 part 3: that line while the profile starts from a single-player save (the same road) */
const char* const kResetMovingText = "Moving your characters into the reset world...";   /* the HOST GAME / JOIN line while the profile is carried into a reset world */
inline std::string ProfOpeningNewGameText(const std::string& name) { return "Opening NEW GAME for \"" + name + "\"..."; }
/* T-201 PP6' (approved 2026-09-29): a profile made on PROFILES - PLAY (or the HOST press) loads it by itself now, so the line
   names nothing more to press. */
inline std::string ProfCreatedAutoText(const std::string& name) { return "Profile \"" + name + "\" created."; }
/* T-201 PP6' - THE PRESS AFTER THE WORLD'S ANSWER, AS PURE STEPS (ui.cpp LoadTick). ready = the world has admitted the picked
   profile and its folder is decided; autoVerdict = coopprof::AutoLoadDecide (0 load, 1 NEW GAME, 2 missing), -1 before ready;
   mode 1 HOST, 2 JOIN; waitedMs since the world answered (HOST) or PLAY (JOIN). */
enum { kLoadStepWait = 0, kLoadStepShow = 1, kLoadStepLate = 2, kLoadStepMissing = 3 };
inline int LoadAdmitStep(int ready, int autoVerdict, unsigned waitedMs, int mode)
{
    if (ready == 0) return waitedMs >= (mode == 1 ? kPressHostStartMs : kPressJoinWorldMs) ? kLoadStepLate : kLoadStepWait;
    return autoVerdict == 2 ? kLoadStepMissing : kLoadStepShow;
}
/* The line while the panel closes: Loading "<profile>"... for a load, Opening NEW GAME for "<profile>"... for a new game. */
inline std::string LoadLineOf(int autoVerdict, const std::string& profile)
{
    return autoVerdict == 0 ? ProfLoadingText(profile) : ProfOpeningNewGameText(profile);
}
/* CANCEL (BACK's place) works until the load or NEW GAME can go: stage 1 (the world admits the profile) and stage 2 (the line up, waiting
   for the engine to take a request - nothing is posted yet); greyed from stage 3 (the panel closes and the post follows). T-220. */
inline int LoadCancelAllowed(int stage) { return stage < 3 ? 1 : 0; }
/* PROFILES' main button (owner 143 / 159): SELECT when HOST GAME's CHANGE opened it, PLAY otherwise. */
inline const char* ProfMainButtonText(int selectMode) { return selectMode != 0 ? "SELECT" : "PLAY"; }
/* T-201 PP6' (owner 134 + 141 + 143): HOST GAME's PROFILE row - the profile the HOST press plays; "<name> (new)" while the world
   has none of this player's yet (made at the press); empty with no world picked. */
inline std::string HostProfileValue(const std::string& name, int isNew, int worldPicked)
{
    if (worldPicked == 0) return std::string();
    return isNew != 0 ? name + " (new)" : name;
}
/* T-201 PP6' fold (owner 176, approved 2026-09-29) - THE ONE PRESS'S BOXES. Each has one OK that returns to HOST GAME or JOIN GAME
   (ui.cpp LoadFail, which also leaves the world). A: CAN'T LOAD - the load could not be posted / the panel did not close / NEW GAME's
   button was not found. B: CAN'T LOAD - the profile's save is not on this computer (played before and no folder, or a folder with no
   quick.save). C: CAN'T HOST - the host's pick could not be sent. D: CAN'T LOAD - the link or the pick changed while loading. */
const char* const kLoadFailText     = "Couldn't load your game.";
/* T-220 (owner 180, approved 2026-09-29): HOST GAME -> CHANGE's DELETE could not edit the world's file - CAN'T DELETE, one OK. */
const char* const kProfDeleteFailText  = "Couldn't delete that profile.";
const char* const kProfDeleteFailTitle = "CAN'T DELETE";
/* what DELETE WORLD and DELETE PROFILE say once their confirm box is answered - the
   delete is for good. A failure line is said when Windows will not let a file go (another program has it open); what was
   deleted before that stays deleted. */
inline std::string WorldDeletedText(const std::string& world) { return "\"" + world + "\" deleted."; }
inline std::string WorldDeleteFailText(const std::string& world)
{ return "Couldn't delete \"" + world + "\": another program is using its files."; }
/* RESET WORLD (HOST GAME): the confirm dialog's words, in two pieces around its keep-buildings tick box (kResetKeepLabel, ticked
   each time the dialog opens): ResetWorldDlgHead above it - the question, what starts over and what every player keeps - and
   ResetWorldDlgTail under it, oldName being the name the world as it was keeps ("<name> - before reset <n>"); then the status line
   while the world server's --reset-world runs, and the line its exit code gives (exitCode -1 = it was not started). */
/* T-1383 (decision 1704; the approved page, version 3 - word for word): one sentence on what happens, one on what every player keeps,
   the three tick boxes (all ticked each time the dialog opens - T-1424, owners 1772 / 1773), the old world's name and the players who aren't here. */
inline std::string ResetWorldDlgHead(const std::string& world)
{
    return "Reset \"" + world + "\" for every player? Towns, people, loot and the time of day start over.\n\n"
           "Every player keeps their characters, gear, money, research and map.";
}
const char* const kResetKeepLabel = "Keep players' buildings and stored items";
const char* const kResetKeepDeadLabel = "Keep named characters who died";
const char* const kResetKeepRelLabel = "Keep how the factions feel about each other";
const char* const kResetHoverDead = "Dead named characters stay dead after the reset.";
const char* const kResetHoverRel = "Factions keep today's standings, with each other and every player.";   /* T-1592 (decision 2081, the approved mock-up): the box mirrors the import's - unticked, every player's own standings start over too */
inline std::string ResetWorldDlgTail(const std::string& oldName)
{
    return "The old world is saved as \"" + oldName + "\". Absent players join the reset world when they next connect.";
}
inline std::string ResetWorldBusyText(const std::string& world)  { return "Resetting \"" + world + "\"..."; }
inline std::string ResetWorldDoneText(const std::string& world)  { return "\"" + world + "\" was reset."; }
inline std::string ResetWorldInUseText(const std::string& world) { return "Couldn't reset \"" + world + "\" - its files are in use."; }
inline std::string ResetWorldFailText(const std::string& world)  { return "Couldn't reset \"" + world + "\"."; }
/* T-1505: RENAME WORLD's words - NEW WORLD's for a name another world has (without its "It is now selected."), shown in the dialog,
   and RESET WORLD's files-in-use line with "rename" for "reset", on the status line (the world server's exit
   swformat::kServerExitWorldLocked: a world server holds the world's lock, or a program has a file in its folder open). */
inline std::string RenameWorldTakenText(const std::string& name) { return "A world named \"" + name + "\" already exists."; }
/* T-1505 fold: RENAME WORLD's two status lines - NEW WORDS for the owner's approval, each one constant (<world> = the world's name) */
const char* const kRenameWorldInUseLine = "Couldn't rename \"<world>\" - its files are in use.";
const char* const kRenameWorldFailLine  = "Couldn't rename \"<world>\". Nothing was changed.";
inline std::string RenameWorldLine(const char* line, const std::string& world)
{
    std::string s(line);
    const std::string::size_type at = s.find("<world>");
    if (at != std::string::npos) s.replace(at, 7, world);
    return s;
}
inline std::string RenameWorldInUseText(const std::string& world) { return RenameWorldLine(kRenameWorldInUseLine, world); }
inline std::string RenameWorldFailText(const std::string& world)  { return RenameWorldLine(kRenameWorldFailLine, world); }
/* The rename's status line by the world server's exit code (store_main.cpp KeepRenameWorld): 0 none (the list shows the new name);
   kServerExitWorldLocked the in-use line; -1 (not started), 1, 2, 6, 7 (refused or failed with nothing changed) the failure line; any
   other code - swformat::kServerExitRenameHalfway (the list's next read finishes it), a crash code - none: the log says it. */
inline std::string RenameWorldOutcomeText(const std::string& world, long long exitCode)
{
    if (exitCode == swformat::kServerExitWorldLocked) return RenameWorldInUseText(world);
    if (exitCode == -1 || exitCode == 1 || exitCode == 2 || exitCode == 6 || exitCode == 7) return RenameWorldFailText(world);
    return std::string();
}
/* 0 = the world was split; swformat::kServerExitWorldLocked = a world server holds the world's lock; anything else (a refusal, a
   failed copy or rename, a crash code such as 3221225477 = 0xC0000005, or -1 = no start at all) = the plain failure line. The code
   is a long long: Windows gives a DWORD, and a crash code cast to long would turn negative and read as "not started". */
inline std::string ResetWorldOutcomeText(const std::string& world, long long exitCode)
{
    if (exitCode == 0) return ResetWorldDoneText(world);
    if (exitCode == swformat::kServerExitWorldLocked) return ResetWorldInUseText(world);
    return ResetWorldFailText(world);
}
/* RESET WORLD is lit only for a picked world, while this game neither hosts nor has opened a world (its world server and files
   would hold the world), the picked world is not in use by this game, and no reset is running. */
inline int ResetWorldLit(int picked, int hostingNow, int worldOpened, int pickedInUse, int resetRunning)
{
    return (picked != 0 && hostingNow == 0 && worldOpened == 0 && pickedInUse == 0 && resetRunning == 0) ? 1 : 0;
}
/* HOST GAME's HOST, NEW WORLD, GAME OPTIONS and DELETE WORLD while a reset runs: greyed whatever their own rule (`lit`) says - the
   reset's world server has the world's files open and is rewriting them, and makes the old world's folder. Each press checks it
   again (ui.cpp), so a press that arrives before the greying is refused too. */
inline int WorldButtonLit(int lit, int resetRunning) { return (lit != 0 && resetRunning == 0) ? 1 : 0; }
inline std::string ProfileDeletedText(const std::string& name) { return "Profile '" + name + "' deleted."; }
inline std::string ProfileDeleteFailText(const std::string& name)
{ return "Couldn't delete profile '" + name + "': another program is using its save."; }
const char* const kSaveNotHereText  = "This profile's save couldn't be found on this computer.";
const char* const kHostPickFailText = "Couldn't host: your profile couldn't be picked.";
const char* const kLoadLinkLostText = "The connection to the world was lost while loading.";
/* T-201 PP6' fold (item 6) - THE LOAD'S POST, AS A PURE STEP (ui.cpp LoadTick stage 2 and LoadTailAct). ready: 1 = the engine takes a
   request now (SaveManager+0xA0 reads 0); 0 = a request is pending (+0xA0 != 0 - readable, and the engine clears it when that request
   is done); -1 = never on this title (no SaveManager, anySavesExist() false, or the post was tried and nothing was posted). A pending
   request is waited on - its own state, read every title frame - up to kLoadPostWaitMs (the 60 s an accepted save is given to finish,
   store.cpp WorldKeySaveTickRow). waitedMs = since the Loading line showed (stage 2) or the panel was told to close (stage 3). */
const unsigned kLoadPostWaitMs = 60000;
enum { kPostWait = 0, kPostGo = 1, kPostFail = 2 };
inline int LoadPostStep(int ready, unsigned waitedMs)
{
    if (ready > 0) return kPostGo;
    if (ready < 0) return kPostFail;
    return waitedMs >= kLoadPostWaitMs ? kPostFail : kPostWait;
}
/* T-201 PP6' fold (item 4): JOIN's PLAY, refused by the world while the one press waits for it to admit the pick (stage 1) - the wait
   ends at once with the world's words (was: 60 s, the pick gone). HOST's refusals end in LoadHostPickStep the same way. */
inline int LoadPickRefused(int loadStage, int loadMode, int verdict) { return (loadStage == 1 && loadMode == 2 && verdict != 0) ? 1 : 0; }
/* PP9 - the SAVE DAMAGED box (whenWords: the LAST PLAYED words, "3 hours ago"); the no-backup CAN'T LOAD text. */
const char* const kSaveDamagedTitle  = "SAVE DAMAGED";
const char* const kSaveDamagedCancel = "CANCEL";
const char* const kSaveDamagedLoad   = "LOAD BACKUP";
inline std::string SaveDamagedText(const std::string& whenWords)
{
    return "This profile's save is damaged. Load the backup from " + whenWords
           + "? Progress the world kept since then is added back.";
}
const char* const kSaveNoBackupText = "This profile's save is damaged and there is no backup.";
/* ui4 - the PLAYERS window (Escape menu). */
const char* const kPlayersTitle       = "PLAYERS";
const char* const kPlayersColPlayer   = "PLAYER";
const char* const kPlayersColFaction  = "FACTION";
const char* const kPlayersColYours    = "YOUR STANCE";
const char* const kPlayersColTheirs   = "THEIR STANCE";
const char* const kPlayersHelp1       = "Your stance is how your characters treat theirs.";
const char* const kPlayersHelp2       = "Each player chooses their own stance.";
const char* const kPlayersClose       = "CLOSE";
const char* const kPlayersNone        = "No other players are connected.";
const char* const kStanceNeutral      = "NEUTRAL";
const char* const kStanceAlly         = "ALLY";
const char* const kStanceEnemy        = "ENEMY";
/* The message line when another player changes theirs ("an" before ALLY / ENEMY is Inferred in the mock-ups - owner to check). */
inline std::string StanceChangedText(const std::string& player, const std::string& stance)
{
    const std::string art = (stance == kStanceAlly || stance == kStanceEnemy) ? std::string("an ") : std::string();
    return player + " now treats you as " + art + stance + ".";
}

/* The Players list: this player "(host)", then each connected player by the name their game sent.  words1 (wording
   audit 12): no state word - being listed means connected. */
inline std::string PanelPlayersText(const std::string& me, const std::vector<std::string>& friends)
{
    std::string s = "PLAYERS\n    " + (me.empty() ? std::string("Host") : me + " (host)");
    for (size_t i = 0; i < friends.size(); ++i)
        s += "\n    " + (friends[i].empty() ? std::string("Unnamed player") : friends[i]);
    if (friends.empty()) s += "\n    Waiting for players...";
    return s;
}

/* mp5 (design-mpmenu1 section 5) - [C] GAME OPTIONS: the rows, their steps and their words.  Every value a row can
   produce is one the notebook's own checks accept (gpoptions.h GpValueOk / GtValueOk, recruitmult.h, and the
   basepolicy / timemode word sets) - the offline suite walks every step of every row to prove it.
   STEP LIMITS: each number row steps through its ladder inside Kenshi's own New Game and Options limits for that row
   (gpoptions.h RuleLimits), so every row reaches both its ends and holds 1.  BASE ATTACKS 0-5 and LIMB LOSS 0-2 show
   Kenshi's words (rulesfile.h Words - the offline suite checks the two agree).  A world value outside the steps (the world
   accepts the wider range of gpoptions.h GpValueOk / GtValueOk) is shown as it is, a word row's as its number, and a step
   from it goes to the nearest choice in that direction.
   gp.ae, gp.dh, gt.civ (no visible effect, design-settings1) and researchmode (hidden until L2c') are not rows. */
enum { kOptTabDifficulty = 0, kOptTabWorld = 1, kOptTabCoop = 2, kOptTabMods = 3, kOptTabCount = 4 };   /* T-247 (owner 1679): MODS, the fourth tab */
/* kOptKindSwitch: a tick box whose values are "on" / "off" (the world server's words); kOptKindAmount: a typing box of digits. */
enum { kOptKindDifficulty = 0, kOptKindWorld = 1, kOptKindTick = 2, kOptKindPick = 3, kOptKindSwitch = 4, kOptKindAmount = 5 };
const int kOptCount = 28;   /* T-1550: + LOADING AREAS; T-1392: + MENUS AND BUILDING; ui5: + PROFILES PER PLAYER; T-556: + RESURRECTION, RESURRECTION FEE, FEE GROWTH; T-1096: + the three import rows; T-247: + DIFFERENT MODS */
const int kOptRowsShown = 12;   /* the most rows one tab has (MULTIPLAYER since T-1096; T-1392: 11 with MENUS AND BUILDING shown; T-1550: 12 with LOADING AREAS too) */
struct OptDef { int tab; const char* key; const char* label; int kind; const char* dflt; };
inline const OptDef* OptDefs()
{
    static const OptDef d[kOptCount] = {
        { kOptTabDifficulty, "gp.gdm", "DAMAGE", kOptKindDifficulty, "1" },
        { kOptTabDifficulty, "gp.cod", "CHANCE OF DEATH", kOptKindDifficulty, "1" },
        { kOptTabDifficulty, "gp.ht", "HUNGER TIME", kOptKindDifficulty, "1" },
        { kOptTabDifficulty, "gp.bs", "BUILDING SPEED", kOptKindDifficulty, "1" },
        { kOptTabDifficulty, "gp.rs", "RESEARCH SPEED", kOptKindDifficulty, "1" },
        { kOptTabDifficulty, "gp.ps", "CRAFTING SPEED", kOptKindDifficulty, "1" },
        { kOptTabDifficulty, "gp.nnm", "NESTS AND CAMPS", kOptKindDifficulty, "1" },
        { kOptTabDifficulty, "gp.bl", "BANDITS LOOT DOWNED CHARACTERS", kOptKindTick, "1" },
        { kOptTabDifficulty, "gp.ep", "EASY PROSPECTING", kOptKindTick, "0" },
        { kOptTabWorld, "gt.pop", "POPULATION", kOptKindWorld, "1" },
        { kOptTabWorld, "gt.squad", "SQUAD SIZE", kOptKindWorld, "1" },
        { kOptTabWorld, "gt.raidsize", "RAID SIZE", kOptKindWorld, "1" },
        { kOptTabWorld, "gt.raidfreq", "RAID FREQUENCY", kOptKindWorld, "1" },
        { kOptTabWorld, "gt.attacks", "BASE ATTACKS", kOptKindPick, "" },   /* no fixed default: the host's own Options value */
        { kOptTabWorld, "gt.limbloss", "LIMB LOSS", kOptKindPick, "" },
        { kOptTabCoop, "recruitmult", "EXTRA RECRUITS IN BARS", kOptKindPick, "auto" },
        { kOptTabCoop, "basepolicy", "BASE ACCESS", kOptKindPick, "shared" },
        { kOptTabCoop, "timemode", "GAME SPEED CONTROL", kOptKindPick, "consensus" },   /* T-1423: coopclock::kTimeModeAbsent's word (the suite checks the two agree) */
        /* T-1392 (owner 1722 / 1723, the approved page): right under GAME SPEED CONTROL, shown only while it is Slowest wins
           (OptRowShown); the default is coopclock::kMenusPauseAbsent's word (owner 969 / 1724 a) - the suite checks the two agree */
        { kOptTabCoop, "menupause", "MENUS AND BUILDING", kOptKindPick, "run" },
        /* T-1550 (owner 1989, the approved page): right under MENUS AND BUILDING, shown only while GAME SPEED CONTROL is Slowest wins
           (OptRowShown); the default is coopclock::kLoadPauseAbsent's word (owner 1989) - the suite checks the two agree */
        { kOptTabCoop, "loadpause", "LOADING AREAS", kOptKindPick, "run" },
        /* ui5 (approved 2026-09-27): the host option prof1 reads (profiles.h kCapMin..kCapMax, default kCapDefault); the
           world server accepts it from the host (store_main.cpp OptionValueOk "profilecap"). */
        { kOptTabCoop, "profilecap", "PROFILES PER PLAYER", kOptKindPick, "3" },
        /* T-556 (owner 485, 491, 497; the wording and layout approved in decision 509): the resurrection options the world
           server keeps (resurrectfee.h) - off, 1000 and steep unless the host changes them. */
        { kOptTabCoop, "resurrect", "RESURRECTION", kOptKindSwitch, "off" },
        { kOptTabCoop, "resurrectfee", "RESURRECTION FEE", kOptKindAmount, "1000" },
        { kOptTabCoop, "resurrectgrowth", "FEE GROWTH", kOptKindPick, "steep" },
        /* T-1096 (owner 1224; the approved page): who may start a profile from a single-player save, and whether its money and
           research come along - the world server keeps them (spimport.h; store_main.cpp OptionValueOk). */
        { kOptTabCoop, "spimport", "IMPORT FROM SINGLE PLAYER", kOptKindPick, "all" },
        { kOptTabCoop, "spimportmoney", "IMPORT INCLUDES MONEY", kOptKindPick, "yes" },
        { kOptTabCoop, "spimportresearch", "IMPORT INCLUDES RESEARCH", kOptKindPick, "yes" },
        /* T-247 (owner 1679, the approved page): the MODS tab's one row - the world server keeps it (modlist.h kModsRuleKey); the default
           is what ModsPolicyOfRule makes of no stored row (owner 2162) - the suite checks the two agree */
        { kOptTabMods, "modcheck", "DIFFERENT MODS", kOptKindPick, "rejected" } };
    return d;
}
struct OptChoice { const char* key; const char* wire; const char* shown; };
const int kOptChoiceCount = 53;   /* T-1550: + LOADING AREAS; T-1392: + MENUS AND BUILDING; ui5: + profilecap 1..16; T-556: + resurrectgrowth; T-1096: + the import rows; + timemode vote and locked; T-1499: + timemode latest */
inline const OptChoice* OptChoices()
{
    static const OptChoice c[kOptChoiceCount] = {
        { "gt.attacks", "0", "Bombardment" }, { "gt.attacks", "1", "High" }, { "gt.attacks", "2", "Normal" }, { "gt.attacks", "3", "Fewer" },
        { "gt.attacks", "4", "Rare" }, { "gt.attacks", "5", "Never" },
        { "gt.limbloss", "0", "Never" }, { "gt.limbloss", "1", "Rare" }, { "gt.limbloss", "2", "Frequent" },
        { "recruitmult", "auto", "Auto" }, { "recruitmult", "1", "1" }, { "recruitmult", "2", "2" }, { "recruitmult", "3", "3" },
        { "recruitmult", "4", "4" },
        { "basepolicy", "shared", "Everyone" }, { "basepolicy", "owner", "Owner only" }, { "basepolicy", "locked", "Locked" },
        { "timemode", "fixed", "Admin only" }, { "timemode", "consensus", "Slowest wins" },
        { "timemode", "vote", "Everyone agrees" }, { "timemode", "latest", "Latest choice wins" }, { "timemode", "locked", "Normal speed only" },
        { "menupause", "run", "Keep running" }, { "menupause", "pause", "Pause everyone" },   /* T-1392 */
        { "loadpause", "run", "Keep running" }, { "loadpause", "pause", "Pause everyone" },   /* T-1550 */
        { "profilecap", "1", "1" }, { "profilecap", "2", "2" }, { "profilecap", "3", "3" }, { "profilecap", "4", "4" },
        { "profilecap", "5", "5" }, { "profilecap", "6", "6" }, { "profilecap", "7", "7" }, { "profilecap", "8", "8" },
        { "profilecap", "9", "9" }, { "profilecap", "10", "10" }, { "profilecap", "11", "11" }, { "profilecap", "12", "12" },
        { "profilecap", "13", "13" }, { "profilecap", "14", "14" }, { "profilecap", "15", "15" }, { "profilecap", "16", "16" },
        { "resurrectgrowth", "steady", "Steady" }, { "resurrectgrowth", "steep", "Steep" },
        { "spimport", "all", "Allowed for everyone" }, { "spimport", "owner", "Owner and admins only" }, { "spimport", "off", "Not allowed" },
        { "spimportmoney", "yes", "Yes" }, { "spimportmoney", "no", "No" },
        { "spimportresearch", "yes", "Yes" }, { "spimportresearch", "no", "No" },
        { "modcheck", "accepted", "Accepted" }, { "modcheck", "rejected", "Rejected" } };
    return c;
}
inline const double* OptLadder(int kind, int* n)
{
    static const double diff[12]  = { 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 2.0, 2.5, 3.0, 4.0, 6.0, 8.0 };
    static const double world[11] = { 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0, 4.0 };
    if (kind == kOptKindDifficulty) { *n = 12; return diff; }
    if (kind == kOptKindWorld) { *n = 11; return world; }
    *n = 0;
    return 0;
}
/* The option shown on `row` of `tab`, or -1 for an empty row. */
inline int OptIndexOf(int tab, int row)
{
    int k = 0;
    for (int i = 0; i < kOptCount; ++i)
    {
        if (OptDefs()[i].tab != tab) continue;
        if (k == row) return i;
        ++k;
    }
    return -1;
}
/* The option whose key is `key`, or -1. */
inline int OptIndexOfKey(const char* key)
{
    for (int i = 0; i < kOptCount; ++i) if (std::string(OptDefs()[i].key) == key) return i;
    return -1;
}
/* T-1392: whether row i is on its tab at all with the screen's values `vals` (indexed like OptDefs) - not greyed, absent: MENUS AND
   BUILDING (and T-1550's LOADING AREAS) only while GAME SPEED CONTROL is Slowest wins. Every other row always is. A hidden row's
   value is kept. */
inline bool OptRowShown(int i, const std::string* vals)
{
    if (i < 0 || i >= kOptCount) return false;
    const std::string key = OptDefs()[i].key;
    if (key != "menupause" && key != "loadpause") return true;
    const int tm = OptIndexOfKey("timemode");
    return vals != 0 && tm >= 0 && vals[tm] == "consensus";
}
/* The option on screen row `row` of `tab` with the values `vals` - the tab's shown rows top to bottom, with no gap where a hidden
   row would be - or -1 for an empty row. */
inline int OptIndexShown(int tab, int row, const std::string* vals)
{
    int k = 0;
    for (int i = 0; i < kOptCount; ++i)
    {
        if (OptDefs()[i].tab != tab || !OptRowShown(i, vals)) continue;
        if (k == row) return i;
        ++k;
    }
    return -1;
}
/* The screen row option i is on with the values `vals`, or -1 (another tab, or hidden). */
inline int OptRowShownOf(int tab, int i, const std::string* vals)
{
    for (int r = 0; r < kOptRowsShown; ++r) if (OptIndexShown(tab, r, vals) == i) return r;
    return -1;
}
/* T-1392 review fix 1: GAME OPTIONS' click codes, as numbers the offline suite can read (ui.cpp UiActionCode holds the same ones and
   checks they agree when it compiles). Rows 0..8 have a code range each for the minus, the plus and the tick box; the tenth row's
   (T-1096), the eleventh row's (T-1392) and the twelfth row's (T-1550) codes are past those ranges. 83..87 are the MODS tab's (T-247,
   T-1375). */
enum { kOptActOpen = 20, kOptActTab0 = 21, kOptActDec0 = 24, kOptActInc0 = 33, kOptActTick0 = 42, kOptActDone = 52, kOptActLowRows = 9,
       kOptActDec9 = 75, kOptActInc9 = 76, kOptActTick9 = 77, kOptActTab3 = 83, kOptActModsOrder = 87,
       kOptActDec10 = 88, kOptActInc10 = 89, kOptActTick10 = 90,
       kOptActDec11 = 96, kOptActInc11 = 97, kOptActTick11 = 98 };
enum { kOptPartDec = 0, kOptPartInc = 1, kOptPartTick = 2 };
/* The click code of screen row r's minus, plus or tick box (kOptPart*), or -1 for a row past kOptRowsShown. */
inline int OptRowAct(int part, int r)
{
    if (r < 0 || r >= kOptRowsShown || part < kOptPartDec || part > kOptPartTick) return -1;
    if (r < kOptActLowRows) return (part == kOptPartDec ? kOptActDec0 : part == kOptPartInc ? kOptActInc0 : kOptActTick0) + r;
    if (r == 9) return part == kOptPartDec ? kOptActDec9 : part == kOptPartInc ? kOptActInc9 : kOptActTick9;
    if (r == 10) return part == kOptPartDec ? kOptActDec10 : part == kOptPartInc ? kOptActInc10 : kOptActTick10;
    if (r == 11) return part == kOptPartDec ? kOptActDec11 : part == kOptPartInc ? kOptActInc11 : kOptActTick11;   /* T-1550 */
    return -1;
}
/* The screen row a row click code names (and *dir = -1 for a minus, 1 for a plus or a tick box), or -1 for any other code. */
inline int OptActRow(int act, int* dir)
{
    for (int r = 0; r < kOptRowsShown; ++r)
        for (int p = kOptPartDec; p <= kOptPartTick; ++p)
            if (OptRowAct(p, r) == act) { if (dir) *dir = (p == kOptPartDec) ? -1 : 1; return r; }
    return -1;
}
/* 1 = the click code goes to GAME OPTIONS' handler (ui.cpp PanelOptAction): the screen's own range, every row's codes, the MODS tab's. */
inline bool OptActRouted(int act)
{
    if (act >= kOptActOpen && act <= kOptActDone) return true;
    if (act >= kOptActTab3 && act <= kOptActModsOrder) return true;
    return OptActRow(act, 0) >= 0;
}
/* How many rows `tab` shows. */
inline int OptTabRows(int tab)
{
    int k = 0;
    for (int i = 0; i < kOptCount; ++i) if (OptDefs()[i].tab == tab) ++k;
    return k;
}
/* The row `tab` shows option i on, or -1. */
inline int OptRowOf(int tab, int i)
{
    for (int r = 0; r < kOptRowsShown; ++r) if (OptIndexOf(tab, r) == i) return r;
    return -1;
}
/* A row drawn as a tick box (the stepper's column holds the box). */
inline bool OptIsTick(int i) { return i >= 0 && i < kOptCount && (OptDefs()[i].kind == kOptKindTick || OptDefs()[i].kind == kOptKindSwitch); }
inline bool OptTickOn(int i, const std::string& v) { return OptIsTick(i) && (v == "1" || v == "on"); }

/* THE RESURRECTION FEE BOX (decision 509): digits only, at most 6 (0 to 999,999 cats). The world server accepts larger
   amounts (resurrectfee.h AmountCode); the box keeps to the approved page's narrower range. */
const int kFeeBoxDigits = 6;
/* What the box keeps of a typed text: its digits, the first kFeeBoxDigits of them - any other key does nothing. */
inline std::string OptFeeBoxFilter(const std::string& typed)
{
    std::string out;
    for (size_t k = 0; k < typed.size() && (int)out.size() < kFeeBoxDigits; ++k)
        if (typed[k] >= '0' && typed[k] <= '9') out += typed[k];
    return out;
}
/* The amount the box's text stands for, without leading zeros ("0050" -> "50", "000" -> "0"); "" when it is empty, holds
   anything but digits, or has more than kFeeBoxDigits digits. */
inline std::string OptFeeCanon(const std::string& v)
{
    if (v.empty() || (int)v.size() > kFeeBoxDigits) return std::string();
    for (size_t k = 0; k < v.size(); ++k) if (v[k] < '0' || v[k] > '9') return std::string();
    const size_t nz = v.find_first_not_of('0');
    return nz == std::string::npos ? std::string("0") : v.substr(nz);
}
/* The row's value for the box's text: the amount typed, or - for an empty box - the value it had when the screen opened. */
inline std::string OptFeeBoxValue(const std::string& typed, const std::string& opened)
{
    const std::string c = OptFeeCanon(typed);
    return c.empty() ? opened : c;
}
/* Kenshi's own money style: c.1,000 (its money bar). */
inline std::string OptMoneyText(long long v)
{
    char b[32];
    _snprintf(b, sizeof b - 1, "%lld", v < 0 ? 0LL : v);
    b[sizeof b - 1] = 0;
    const std::string d(b);
    std::string out;
    for (size_t k = 0; k < d.size(); ++k)
    {
        if (k > 0 && (d.size() - k) % 3 == 0) out += ',';
        out += d[k];
    }
    return "c." + out;
}
/* The hover note of RESURRECTION FEE (T-1198, the approved page version 2): the prices a player pays with none to three of
   their brought-back characters alive, the host's amount and growth filled in, and on a second line what makes it rise -
   or, at an amount of 0, that it is free. Empty while RESURRECTION is not ticked. */
inline std::string OptFeeNoteText(const std::string& on, const std::string& amount, const std::string& growth)
{
    if (on != "on") return std::string();
    const std::string a = OptFeeCanon(amount);
    long long n = 0;
    for (size_t k = 0; k < a.size(); ++k) n = n * 10 + (a[k] - '0');
    if (n == 0) return "Bringing back a fallen character is free.";
    const int g = swfee::GrowthCode(growth) == swfee::kGrowthSteady ? swfee::kGrowthSteady : swfee::kGrowthSteep;
    std::string s = "Price: free, then ";
    for (int alive = 1; alive <= 3; ++alive) s += (alive > 1 ? ", " : "") + OptMoneyText(swfee::PriceFor(n, g, alive).price);
    return s + " ...\nRises with brought-back characters still alive.";
}
/* Whether row i is lit (not greyed) with the screen's values `vals` (indexed like OptDefs): RESURRECTION FEE and FEE GROWTH
   grey while RESURRECTION is not ticked; FEE GROWTH also greys at an amount of 0 (always free). Their values are kept. */
inline bool OptRowLit(int i, const std::string* vals)
{
    if (i < 0 || i >= kOptCount) return false;
    const std::string k = OptDefs()[i].key;
    if (k == spimport::kKeyMoney || k == spimport::kKeyResearch)   /* T-1096: greyed while IMPORT FROM SINGLE PLAYER is Not allowed */
    {
        const int mode = OptIndexOfKey(spimport::kKeyMode);
        return mode >= 0 && spimport::IncludesRowLit(vals[mode]);
    }
    if (k != swfee::kKeyAmount && k != swfee::kKeyGrowth) return true;
    const int on = OptIndexOfKey(swfee::kKeyOn);
    if (on < 0 || vals[on] != "on") return false;
    if (k == swfee::kKeyAmount) return true;
    const int am = OptIndexOfKey(swfee::kKeyAmount);
    return am >= 0 && OptFeeCanon(vals[am]) != "0";
}
/* GAME OPTIONS IN A RUNNING WORLD (mockups-t1158.md screen 6, decision 6 a): every player sees the world's rules; only a game the
   world server counts an admin now changes them. On the title screen (inWorld 0) the screen is the host's own and always works.
   1 = the arrows, the tick boxes, the RESURRECTION FEE box and DEFAULTS work. */
inline int OptControlsLit(int inWorld, int adminNow) { return (inWorld == 0 || adminNow != 0) ? 1 : 0; }
/* The line over DEFAULTS and DONE while the controls are greyed, else "". */
inline std::string OptAdminOnlyLine(int inWorld, int adminNow)
{
    return OptControlsLit(inWorld, adminNow) != 0 ? std::string() : std::string("Only an admin can change these.");
}
/* Whether row i's own control (its arrows, its tick box or the fee box) can change it: the controls work and the row is lit. */
inline bool OptRowChangeable(int i, const std::string* vals, int controlsLit) { return controlsLit != 0 && OptRowLit(i, vals); }
/* Whether row i can have a hover note on GAME OPTIONS (shown only while the mouse is over its label or its control): every
   row since T-1198. Whether it has one NOW is OptHoverText's answer (a greyed fee row has none). */
inline bool OptHasHoverNote(int i) { return i >= 0 && i < kOptCount; }
/* Row i's hover note with the screen's values `vals` (indexed like OptDefs), or "" for none. T-1198 (the approved page,
   version 2, owner 2026-11-02): the words are the page's exactly; a '\n' starts the note's second line. EXTRA RECRUITS IN
   BARS, BASE ACCESS, GAME SPEED CONTROL, RESURRECTION FEE and FEE GROWTH say what the value now set means; RESURRECTION FEE
   names the real prices (OptFeeNoteText). A greyed fee row (RESURRECTION not ticked; FEE GROWTH also at an amount of 0) has
   none, and so has a value outside the choices of EXTRA RECRUITS IN BARS, BASE ACCESS or GAME SPEED CONTROL. No note holds a '#' (MyGUI reads it as a colour code). */
inline std::string OptHoverText(int i, const std::string* vals)
{
    if (!OptHasHoverNote(i)) return std::string();
    const std::string k = OptDefs()[i].key;
    const std::string v = vals[i];
    if (k == "gp.gdm") return "Damage from every hit, both sides.";
    if (k == "gp.cod") return "Chance a knocked-out character dies, your squad too.";
    if (k == "gp.ht") return "How long food lasts. Higher means less hunger.";
    if (k == "gp.nnm") return "How many animal nests and bandit camps.\nOnly in areas nobody has visited.";
    if (k == "gt.pop") return "How many people roam the world.\nNew arrivals only.";
    if (k == "gt.squad") return "People per roaming squad.\nNew squads only.";
    if (k == "modcheck") return "When a joining player's mods differ from the world's.\nAccepted: they join with a warning.\nRejected: they are turned away.";   /* T-247 (the approved page's words, three lines of at most 60: they do not fit in two) */
    if (k == "recruitmult")
    {
        if (v == "auto") return "Bars offer one set of recruits per player, up to 4.";
        return std::string();
    }
    if (k == "basepolicy")
    {
        const char* const both = "\nChests only. Teammates always share your whole base.";
        if (v == "shared") return std::string("Any player can open your chests.") + both;
        if (v == "owner") return "Others can't open your chests, machines or locked doors,\nor damage your buildings. Teammates always share your base.";   /* owner 2259 */
        if (v == "locked") return std::string("Other players must pick locked chests.") + both;   /* owner 2247 */
        return std::string();
    }
    if (k == "timemode")
    {
        if (v == "fixed") return "An admin sets the speed. No admin online: normal speed.";
        if (v == "consensus") return "The slowest player's choice is used.\nOne player pausing pauses everyone.";
        if (v == "vote") return "The speed changes only when every player picks it.";
        if (v == "latest") return "Any player can set the speed for everyone.";   /* T-1499 (owner 1927) */
        if (v == "locked") return "Always normal speed. Nobody can pause.";
        return std::string();
    }
    if (k == "menupause")   /* T-1392 (the approved page's words) */
    {
        if (v == "run") return "A player's open menu or build mode pauses nobody.";
        if (v == "pause") return "A player's open menu or build mode pauses everyone.";
        return std::string();
    }
    if (k == "loadpause")   /* T-1550 (the approved page's words) */
    {
        if (v == "run") return "A player loading new ground pauses nobody else.";
        if (v == "pause") return "A player loading new ground pauses everyone until done.";
        return std::string();
    }
    if (k == swfee::kKeyOn) return "Fallen characters can be brought back (FALLEN tab).\nThey return without their gear.";
    if (k == swfee::kKeyAmount || k == swfee::kKeyGrowth)
    {
        if (!OptRowLit(i, vals)) return std::string();
        if (k == swfee::kKeyGrowth)
            return swfee::GrowthCode(v) == swfee::kGrowthSteady ? "The price rises evenly with each one currently reanimated."
                                                                : "The price climbs fast with each one currently reanimated.";
        const int on = OptIndexOfKey(swfee::kKeyOn), gr = OptIndexOfKey(swfee::kKeyGrowth);
        if (on < 0 || gr < 0) return std::string();
        return OptFeeNoteText(vals[on], v, vals[gr]);
    }
    if (k == "spimport") return "Start a profile with a single-player save's squad.\nNo buildings.";
    return std::string();
}
/* The notebook's float text: the same %.9g of a float that settings.cpp writes, so the texts compare equal. */
inline std::string OptFloatText(double d)
{
    char b[48];
    _snprintf(b, sizeof b - 1, "%.9g", (double)(float)d);
    b[sizeof b - 1] = 0;
    return std::string(b);
}
/* The value as the notebook stores it, or "" when row i cannot hold it. */
inline std::string OptCanon(int i, const std::string& v)
{
    if (i < 0 || i >= kOptCount) return std::string();
    const OptDef& d = OptDefs()[i];
    if (d.kind == kOptKindTick) return (v == "0" || v == "1") ? v : std::string();
    if (d.kind == kOptKindSwitch) return (v == "on" || v == "off") ? v : std::string();
    if (d.kind == kOptKindAmount) return OptFeeCanon(v);
    if (d.kind == kOptKindPick)
    {
        for (int c = 0; c < kOptChoiceCount; ++c)
            if (std::string(OptChoices()[c].key) == d.key && v == OptChoices()[c].wire) return v;
        const std::string k = d.key;   /* BASE ATTACKS / LIMB LOSS: any whole number the world accepts, as a number */
        if ((k == "gt.attacks" || k == "gt.limbloss") && coopgp::GtValueOk(k, v))
        {
            std::string t = v;
            while (t.size() > 1 && t[0] == '0') t.erase(0, 1);
            return t;
        }
        return std::string();
    }
    double x = 0.0;
    if (!coopgp::GpKindValueOk(coopgp::kGpFloat, v, &x)) return std::string();   /* a value the world refuses is never shown */
    return OptFloatText(x);
}
/* One step of row i: dir -1 down, +1 up (a tick box flips; a typing box does not step).  At an end the same value comes
   back.  A value between two steps (a world recorded elsewhere) moves to the next step in that direction. */
inline std::string OptStep(int i, const std::string& cur, int dir)
{
    if (i < 0 || i >= kOptCount) return cur;
    const OptDef& d = OptDefs()[i];
    if (d.kind == kOptKindTick) return cur == "1" ? std::string("0") : std::string("1");
    if (d.kind == kOptKindSwitch) return cur == "on" ? std::string("off") : std::string("on");
    if (d.kind == kOptKindAmount) return cur;
    if (d.kind == kOptKindPick)
    {
        std::vector<std::string> w;
        for (int c = 0; c < kOptChoiceCount; ++c) if (std::string(OptChoices()[c].key) == d.key) w.push_back(OptChoices()[c].wire);
        int at = -1;
        for (int k = 0; k < (int)w.size(); ++k) if (w[(size_t)k] == cur) at = k;
        double x = 0.0, y = 0.0;
        if (at < 0 && coopgp::GpParseNumber(cur, &x))
        {   /* a world value that is none of the choices (a number set in rules.txt): the nearest choice in that direction */
            std::string best = cur;
            double gap = 0.0;
            for (size_t k = 0; k < w.size(); ++k)
            {
                if (!coopgp::GpParseNumber(w[k], &y) || (dir > 0 ? y <= x : y >= x)) continue;
                const double g = dir > 0 ? y - x : x - y;
                if (best == cur || g < gap) { best = w[k]; gap = g; }
            }
            return best;
        }
        if (at < 0) return w.empty() ? cur : w[0];
        const int to = at + (dir > 0 ? 1 : -1);
        return (to < 0 || to >= (int)w.size()) ? cur : w[(size_t)to];
    }
    int n = 0;
    const double* l = OptLadder(d.kind, &n);
    double lo = 0.0, hi = 0.0;   /* the row's steps are the ladder's inside Kenshi's own limits for it */
    if (!coopgp::LimitsOf(d.key, &lo, &hi)) { lo = 0.0; hi = 1e9; }
    double x = 0.0;
    if (!coopgp::GpParseNumber(cur, &x)) return OptFloatText(1.0);
    if (dir > 0) { for (int k = 0; k < n; ++k) if (l[k] > x + 1e-6 && l[k] >= lo - 1e-9 && l[k] <= hi + 1e-9) return OptFloatText(l[k]); }
    else         { for (int k = n - 1; k >= 0; --k) if (l[k] < x - 1e-6 && l[k] >= lo - 1e-9 && l[k] <= hi + 1e-9) return OptFloatText(l[k]); }
    return cur;
}
inline bool OptCanStep(int i, const std::string& cur, int dir) { return OptStep(i, cur, dir) != cur; }
/* What row i shows for its value: "1.0x", "0.25x", a choice's words, or "Unknown".  A tick box shows nothing; a typing
   box shows its digits. */
inline std::string OptShown(int i, const std::string& cur)
{
    if (i < 0 || i >= kOptCount) return std::string();
    const OptDef& d = OptDefs()[i];
    if (d.kind == kOptKindTick || d.kind == kOptKindSwitch) return std::string();
    if (d.kind == kOptKindAmount) return cur;
    if (cur.empty()) return "Unknown";
    if (d.kind == kOptKindPick)
    {
        for (int c = 0; c < kOptChoiceCount; ++c)
            if (std::string(OptChoices()[c].key) == d.key && cur == OptChoices()[c].wire) return OptChoices()[c].shown;
        return cur;
    }
    double x = 0.0;
    if (!coopgp::GpParseNumber(cur, &x) || x < 0.0) return cur;
    const long long hundredths = (long long)(x * 100.0 + 0.5);
    const long long frac = hundredths % 100;
    std::string s = PanelNum(hundredths / 100) + ".";
    if (frac == 0) s += "0";
    else if (frac % 10 == 0) s += PanelNum(frac / 10);
    else s += (frac < 10 ? std::string("0") : std::string()) + PanelNum(frac);
    return s + "x";
}
/* The panel's status line when GAME OPTIONS is pressed for a world whose rules.txt is on disk and cannot be read: GAME OPTIONS
   stays closed. */
inline std::string PanelRulesUnreadableText()
{
    return "This world's rules.txt can't be read. Close any program using it and try again.";
}
/* The notebook's options.txt (`v1<TAB>key<TAB>value` per line, store_main.cpp OptionsParseInto) as a map. */
inline void OptParseFile(const std::string& text, std::map<std::string, std::string>* out)
{
    size_t at = 0;
    while (at < text.size())
    {
        size_t e = text.find('\n', at);
        if (e == std::string::npos) e = text.size();
        std::string line = text.substr(at, e - at);
        at = e + 1;
        if (!line.empty() && line[line.size() - 1] == '\r') line.erase(line.size() - 1);
        const size_t t1 = line.find('\t');
        if (t1 == std::string::npos || line.substr(0, t1) != "v1") continue;
        const size_t t2 = line.find('\t', t1 + 1);
        if (t2 == std::string::npos || t2 == t1 + 1) continue;
        std::string val = line.substr(t2 + 1);
        const size_t t3 = val.find('\t');
        if (t3 != std::string::npos) val = val.substr(0, t3);
        (*out)[line.substr(t1 + 1, t2 - t1 - 1)] = val;
    }
}
/* The rows whose value differs from what the screen opened with, as (key, notebook text).  Only these are handed on:
   a row the host did not change stays whatever the world (or, for a new world, the host's save) already has. */
inline std::vector<std::pair<std::string, std::string> > OptChanged(const std::string* now, const std::string* was)
{
    std::vector<std::pair<std::string, std::string> > out;
    for (int i = 0; i < kOptCount; ++i)
    {
        const std::string c = OptCanon(i, now[i]);
        if (!c.empty() && c != OptCanon(i, was[i])) out.push_back(std::make_pair(std::string(OptDefs()[i].key), c));
    }
    return out;
}

/* A HOST / JOIN PRESS PREPARES; THE GAME KEEPS ITS ROLE ONLY INTO A WORLD (owner decision 470). The press arms the role at the
   title because the world must answer before the world can start (its profile lobby, the profile admitted, the save folder decided).
   Once the panel and its steps are done, the title pump asks this every tick and cancels the role when the title is back with no
   world on its way, so a player never holds a host or joiner role while Kenshi's own CONTINUE / NEW GAME / LOAD GAME / IMPORT GAME
   show. ui.cpp keeps the phase: kPrepArmed - a press armed the role (its panel steps run while the panel is open); kPrepWindowWait -
   the press opened Kenshi's NEW GAME window and it has not been seen up yet; kPrepWindowSeen - that window has been seen up;
   kPrepPosted - the press posted the load. */
enum PrepPhase { kPrepNone = 0, kPrepArmed = 1, kPrepWindowWait = 2, kPrepWindowSeen = 3, kPrepPosted = 4 };
struct PrepFacts
{
    int phase;          /* PrepPhase */
    int roleSingle;     /* the role is single already (a CANCEL, a failure box or another leave came first) */
    int panelWanted;    /* the MULTIPLAYER panel is open - its own CANCEL / X / Escape leave */
    int pressBusy;      /* a press or its load steps are running */
    int requestCode;    /* SaveManager+0xA0: 0 none, 1 save, 2 load, 3 import, 4 new game; -1 unreadable */
    int reshowPending;  /* a refused NEW GAME's window comes back on the next title tick */
    int windowShown;    /* Kenshi's NEW GAME window is up */
    unsigned waitedMs;  /* kPrepWindowWait: ms since the press opened the NEW GAME window */
    PrepFacts() : phase(0), roleSingle(0), panelWanted(0), pressBusy(0), requestCode(0), reshowPending(0), windowShown(0), waitedMs(0) {}
};
/* kPrepWindowWait's end: the NEW GAME window the press opened (or a request) appears within this; otherwise the role is cancelled
   like a back-out. Asked every tick, never a one-shot wait. */
const unsigned kPrepWindowWaitMs = 5000;
/* kPrepKeep - nothing changes; kPrepCancel - leave (role single, the world server's link closed); kPrepSeen - the NEW GAME window is up
   (the phase becomes kPrepWindowSeen); kPrepForget - the role is single already, the phase goes; kPrepUnread - the engine's pending
   request cannot be read, so whether a world is on its way is unknown: the role is kept; kPrepCancelForeign - a load, import or new game
   the press did not post (Kenshi's own CONTINUE / LOAD GAME / IMPORT GAME, which stay clickable beside the NEW GAME window): the role is
   left before that request runs, so it runs as a single-player game. The press's own requests: kPrepPosted's load, and the new game
   (code 4) from the NEW GAME window it opened. */
enum PrepStepKind { kPrepKeep = 0, kPrepCancel = 1, kPrepSeen = 2, kPrepForget = 3, kPrepUnread = 4, kPrepCancelForeign = 5 };
inline int PrepStep(const PrepFacts& f)
{
    if (f.phase == kPrepNone) return kPrepKeep;
    if (f.roleSingle != 0) return kPrepForget;
    if (f.panelWanted != 0 || f.pressBusy != 0) return kPrepKeep;
    if (f.requestCode >= 2 && f.requestCode <= 4)
    {
        if (f.phase == kPrepPosted) return kPrepKeep;
        if (f.requestCode == 4 && (f.phase == kPrepWindowWait || f.phase == kPrepWindowSeen)) return kPrepKeep;
        return kPrepCancelForeign;
    }
    if (f.reshowPending != 0) return kPrepKeep;
    if (f.phase == kPrepWindowWait)
    {
        if (f.windowShown != 0) return kPrepSeen;
        if (f.waitedMs < kPrepWindowWaitMs) return kPrepKeep;   /* the window this press opened is not up yet */
    }
    else if (f.phase == kPrepWindowSeen && f.windowShown != 0) return kPrepKeep;
    if (f.requestCode < 0) return kPrepUnread;
    return kPrepCancel;
}
/* STOPPING THE WORLD SERVER THIS GAME STARTED, when this game leaves a HOST without a world: its hidden close window is sent WM_CLOSE
   (looked for again until it is found - the server makes it first, and a close during its start-up waits for the step in hand); it then
   writes every queued write and ends, the same quit as its own close button. It is ended outright only when it has not ended within
   kNbStopGraceMs - the world server's own drain limit (store_main.cpp kQuitWaitMs, 60 s) and 5 s more. Asked every tick, never waited
   on. kNbStopDone: the process has ended (by itself, or after the end); kNbStopEnd: end it now; kNbStopWait: ask again next tick;
   kNbStopGiveUp: TerminateProcess was called kNbStopEndWaitMs ago and the exit is still not seen - the handle is dropped and the stop
   is over (a port it still holds fails the next HOST into its own failure box). */
const unsigned kNbStopGraceMs = 65000;
const unsigned kNbStopEndWaitMs = 5000;
enum NbStopStepKind { kNbStopWait = 0, kNbStopDone = 1, kNbStopEnd = 2, kNbStopGiveUp = 3 };
inline int NbStopStep(int exited, int ended, unsigned waitedMs, unsigned sinceEndMs)
{
    if (exited != 0) return kNbStopDone;
    if (ended != 0) return sinceEndMs >= kNbStopEndWaitMs ? kNbStopGiveUp : kNbStopWait;   /* the exit is normally seen on a later tick */
    return waitedMs >= kNbStopGraceMs ? kNbStopEnd : kNbStopWait;
}
/* kPrepCancelForeign's reason, for its log line. */
inline const char* PrepForeignWhy(int requestCode)
{
    if (requestCode == 2) return "Kenshi's own CONTINUE / LOAD GAME asked for a load the press did not post - it loads as a single-player game";
    if (requestCode == 3) return "Kenshi's own IMPORT GAME asked for an import the press did not post - it runs as a single-player game";
    return "a new game the press did not open was asked for - it starts as a single-player game";
}
/* The cancel's reason, for its log line. */
inline const char* PrepCancelWhy(int phase)
{
    if (phase == kPrepWindowSeen) return "the NEW GAME window closed without starting a world";
    if (phase == kPrepPosted) return "the load did not start a world";
    if (phase == kPrepWindowWait) return "the NEW GAME window did not come up";
    return "the MULTIPLAYER panel closed before a world started";
}

/* T-1390 (F1116) - THE QUIET NOTICE'S STRIP (the loading screen's progress line and the connection-problem notice).
   Its layers, tried in this order: the first one the game's layer list knows is the one it is made on. Kenshi's loading screen
   is a full-window picture whose root is on "Top" (Kenshi_LoadingScreen.layout:3-4, Read), and core_layer.xml draws only
   "Pointer" above "Top" (Read). "Top" is a SharedLayer: MyGUI draws a shared layer's widgets in texture batches, not one above
   another, so raising the strip inside Top cannot put it over the loading picture (Inferred from MyGUI's layer design; a
   picture whose texture is set after the strip is batched after it). "Pointer" holds only the mouse pointer and takes no
   clicks (Pick=false, Read) - the strip takes none either. Info and Popup stay as the fall-backs for a layer list that has
   no Pointer. */
const int kQuietLayerCount = 3;
inline const char* QuietLayerAt(int k)
{
    if (k == 0) return "Pointer";
    if (k == 1) return "Info";
    if (k == 2) return "Popup";
    return "";
}
/* The strip's approved width: 30% of the view, at least 360 px, never wider than the view less 20. */
inline int QuietBaseWidth(int viewW)
{
    int w = (viewW * 30) / 100;
    if (w < 360) w = 360;
    if (w > viewW - 20) w = viewW - 20;
    return w;
}
/* The strip's width for its words: the approved width, or wider - the MEASURED text width plus the text skin's margin, the
   strip's inset around the line and 8 px of slack - never wider than the view less 20. A text width of 0 or less (nothing
   measured) keeps the approved width. */
inline int QuietStripWidth(int viewW, int textW, int marginW, int inset)
{
    const int base = QuietBaseWidth(viewW);
    int want = textW > 0 ? textW + (marginW > 0 ? marginW : 0) + (inset > 0 ? inset : 0) + 8 : base;
    if (want < base) want = base;
    if (want > viewW - 20) want = viewW - 20;
    return want;
}

/* T-1390 (owner decision 1730, mock-up build/pages/load-progress-panel-mockup.html): THE LOADING SCREEN'S PROGRESS PANEL - the words
   (cooppre::PreProgressText, unchanged from decision 1715) over a bar, in a panel just above Kenshi's LOADING box, centred on it and a
   little wider. The box: Kenshi_LoadingScreen.layout's LoadingPanel, position_real 0.34375 0.657407 0.3125 0.277778 of the window (Read),
   kept here in millionths. Pure: every rectangle below is from the window size and the measured words. */
const int kLoadBoxXm = 343750, kLoadBoxYm = 657407, kLoadBoxWm = 312500, kLoadBoxHm = 277778;
inline int LoadBoxPart(int v, int m) { return (int)(((long long)v * m + 500000LL) / 1000000LL); }
inline int LoadBoxLeft(int vw) { return LoadBoxPart(vw, kLoadBoxXm); }
inline int LoadBoxTop(int vh) { return LoadBoxPart(vh, kLoadBoxYm); }
inline int LoadBoxWidth(int vw) { return LoadBoxPart(vw, kLoadBoxWm); }
/* the panel's fixed parts (px): the words' and the bar's inset from the panel's edges, the space between them, the bar's height
   (Kenshi_ProgressBarEmptySkin's own 16), and the space between the panel's bottom and the box's top */
const int kLoadPanelPadX = 16, kLoadPanelPadY = 10, kLoadPanelGap = 8, kLoadPanelBarH = 16, kLoadPanelPct = 52;
inline int LoadPanelGapAbove(int vh) { const int g = vh / 150; return g < 4 ? 4 : g; }
/* its width: 52% of the window (the mock-up), never narrower than the box plus 40, and as wide as the measured words need (words +
   both insets + 8 slack); never wider than the window less 20 */
inline int LoadPanelWidth(int vw, int textW)
{
    int w = (vw * kLoadPanelPct) / 100;
    const int box = LoadBoxWidth(vw) + 40;
    if (w < box) w = box;
    const int need = textW > 0 ? textW + 2 * kLoadPanelPadX + 8 : 0;
    if (need > w) w = need;
    if (w > vw - 20) w = vw - 20;
    return w < 0 ? 0 : w;
}
/* 1 = words of this measured width fit on one line in the widest panel this window allows (else the next smaller font is tried) */
inline int LoadPanelWordsFit(int vw, int textW) { return textW + 2 * kLoadPanelPadX + 8 <= vw - 20 ? 1 : 0; }
/* the fonts tried for the words, largest first: Kenshi's own floater fonts (data/gui/fonts: 26, 22 and the small one) - the first whose
   words fit is used; the largest is about twice the strip's line */
const int kLoadPanelFontCount = 3;
inline const char* LoadPanelFontAt(int k)
{
    if (k == 0) return "Kenshi_FloaterFont_Large";
    if (k == 1) return "Kenshi_FloaterFont_Medium";
    if (k == 2) return "Kenshi_FloaterFont_Small";
    return "";
}
/* T-1390 (T2477 look; the page's words are ~22 px at 960 wide, twice the font's own 14 px line as built): the words' line height - twice the
   font's own, less only when the words (defTextW wide at the font's own height) would not fit on one line in the widest panel the window
   allows; never below the font's own. 0 = no own height known. */
inline int LoadPanelWordsHeight(int vw, int defH, int defTextW)
{
    if (defH <= 0) return 0;
    int h = 2 * defH;
    const int maxText = vw - 20 - 2 * kLoadPanelPadX - 8;
    if (defTextW > 0 && maxText > 0 && (long long)defTextW * h > (long long)maxText * defH) h = (int)(((long long)maxText * defH) / defTextW);
    return h < defH ? defH : h;
}
struct LoadPanelBox { int x, y, w, h; int tx, ty, tw, th; int bx, by, bw, bh; };
/* the panel's rectangle (window coordinates) and its words' and bar's (the panel's own): centred on the box, its bottom
   LoadPanelGapAbove above the box's top, never above the window's top; lineH = the measured words' height (0 = 32) */
inline LoadPanelBox LoadPanelLayout(int vw, int vh, int textW, int lineH)
{
    LoadPanelBox b;
    const int lh = lineH > 0 ? lineH : 32;
    b.w = LoadPanelWidth(vw, textW);
    b.h = kLoadPanelPadY + lh + kLoadPanelGap + kLoadPanelBarH + kLoadPanelPadY;
    const int cx = LoadBoxLeft(vw) + LoadBoxWidth(vw) / 2;
    b.x = cx - b.w / 2;
    if (b.x > vw - 10 - b.w) b.x = vw - 10 - b.w;
    if (b.x < 10) b.x = 10;
    b.y = LoadBoxTop(vh) - LoadPanelGapAbove(vh) - b.h;
    if (b.y < 0) b.y = 0;
    b.tx = kLoadPanelPadX; b.ty = kLoadPanelPadY; b.tw = b.w - 2 * kLoadPanelPadX; b.th = lh;
    b.bx = kLoadPanelPadX; b.by = kLoadPanelPadY + lh + kLoadPanelGap; b.bw = b.w - 2 * kLoadPanelPadX; b.bh = kLoadPanelBarH;
    return b;
}
/* a second line of words (lineH high) below the bar: the panel grows upwards by it and a gap, its bottom stays; the answer is the
   line's top inside the panel */
inline int LoadPanelAddLine(LoadPanelBox* b, int lineH)
{
    const int more = kLoadPanelGap + (lineH > 0 ? lineH : 0);
    const int top = b->by + b->bh + kLoadPanelGap;
    b->h += more;
    b->y = b->y > more ? b->y - more : 0;
    return top;
}
/* THE BAR: a fill of 0-100 (a / b), or one of these */
const int kLoadFillSliding = -1;   /* the size is not known yet: a short piece slides back and forth */
const int kLoadFillHidden = -2;    /* the connection-problem words are up: no bar until the link is back */
const int kLoadFillNone = -100;    /* nothing shown or logged yet */
/* the fill from the bytes in and the bytes wanted: floor(got * 100 / want), never above 100; nothing wanted is full (nothing to get) */
inline int LoadPanelFillPct(unsigned long long got, unsigned long long want)
{
    if (want == 0ULL || got >= want) return 100;
    const unsigned long long p = want > 184467440737095ULL ? got / (want / 100ULL) : (got * 100ULL) / want;   /* no overflow past 2^64 / 100 */
    return p >= 100ULL ? 99 : (int)p;   /* got < want here: never full (the big-size division can round up) */
}
inline int LoadPanelFillW(int trackW, int pct)
{
    if (trackW <= 0 || pct <= 0) return 0;
    return pct >= 100 ? trackW : (int)(((long long)trackW * pct) / 100LL);
}
/* the sliding piece: 22% of the track (the mock-up), there and back once every 2 * kLoadSlideMs - moved by the drawing each frame,
   decides nothing */
const unsigned int kLoadSlideMs = 1800u;
inline int LoadPanelSlidePieceW(int trackW) { const int p = (trackW * 22) / 100; return p < 1 ? (trackW > 0 ? 1 : 0) : p; }
inline int LoadPanelSlideX(int trackW, int pieceW, unsigned int ms, unsigned int periodMs)
{
    const int travel = trackW - pieceW;
    if (travel <= 0 || periodMs == 0u) return 0;
    const unsigned int ph = ms % (2u * periodMs);
    const unsigned int t = ph < periodMs ? ph : 2u * periodMs - ph;
    return (int)(((long long)travel * t) / periodMs);
}
/* the panel's log line: due at each ON (the caller's), and at each bar change - a change of kind (filling / sliding / hidden), a move of
   10 points or more since the last logged fill, or the bar becoming full; never past the cap */
inline int LoadPanelLogDue(int fill, int loggedFill, int logged, int cap)
{
    if (logged >= cap) return 0;
    if (loggedFill == kLoadFillNone) return 1;
    if (fill < 0 || loggedFill < 0) return fill != loggedFill ? 1 : 0;
    if (fill == 100 && loggedFill != 100) return 1;
    const int d = fill > loggedFill ? fill - loggedFill : loggedFill - fill;
    return d >= 10 ? 1 : 0;
}
inline std::string LoadPanelFillText(int fill)
{
    if (fill == kLoadFillSliding) return "sliding";
    if (fill == kLoadFillHidden) return "hidden";
    if (fill < 0) return "none";
    char b[16]; std::sprintf(b, "%d", fill > 100 ? 100 : fill);
    return std::string(b);
}

}   /* namespace coopui */
