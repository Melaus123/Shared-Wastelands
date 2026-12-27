/* src/common/bugreport.h - REPORT A BUG: every pure decision behind the bug report (T-461; owner decisions 364-378).
 *
 * The player writes what happened; the game packs that text, its own logs of this launch and the two launches before it,
 * Kenshi's crash file when one of those two earlier launches crashed, and each nearby player's current log into ONE zip file
 * under kPackLimit bytes, with every
 * IP address removed from every log, and posts it to the report relay (a Cloudflare Worker that forwards it to the
 * developers' Discord - tools/relay/bug-report-worker.js). This header holds what can be decided without a game, a window or
 * a network, so the offline suite (src/coop-test/test_main.cpp) can pin it:
 *   - the approved words of every screen (build/pages/bug-report-mockup.html) and the description rule (370, 371);
 *   - the IP scrub (365): IPv4 and IPv6 addresses become a tag; loopback / unspecified addresses, ports and names stay; in the
 *     same pass a player's 32-character identity code is cut to its first 8 characters; before it, the user's Windows name in every
 *     folder path and the folders a program names (ScrubPaths, ScrubWords);
 *   - the compressor: raw DEFLATE (RFC 1951) in independent segments of about kSegRaw raw bytes, each ending byte-aligned,
 *     so the oldest segments of a log can be dropped after compression without compressing again;
 *   - CRC-32 combination, so a log cut at a segment boundary still gets its exact zip CRC;
 *   - the size budget and its cutting order (372, 581): the two earlier launches' logs first (the launch that crashed is
 *     cut last of the two; with no crash, the log from two launches ago goes first), then nearby players' logs, then this
 *     launch's log, then the crash file, oldest part first within each log;
 *   - the zip and multipart/form-data layouts;
 *   - the nearby-log messages LOG_ASK / LOG_REPLY / LOG_PART (game-to-game, through the world server) and the bundle LOG_PART
 *     carries; an asked game's short queue of waiting asks and the report's 'Nearby players:' note built from the replies (T-1401 2b);
 *   - which crash file counts, and which of the two earlier launches it ended (367 a, 581), and when the wait for nearby
 *     players ends.
 *
 * Pure: no global state, no OS call, no MyGUI. C++03 (VS2010 v100): no auto, no nullptr, no range-for.
 */
#ifndef COOP_COMMON_BUGREPORT_H
#define COOP_COMMON_BUGREPORT_H

#include <cstddef>
#include <cstring>
#include <cstdio>
#include <string>
#include <vector>
#include <utility>
#include "storemeta.h"   /* coopstore::Crc32 - CRC-32 IEEE, the zip definition */
#include "panelfit.h"    /* T-1631: the panel's row and gap sizes (coopui::PanelGapOf) */

namespace coopbug {

/* ---------------------------------------------------------------------------------------------------------------------
   THE RELAY. The one address the report is posted to: the Cloudflare Worker that forwards it to the developers' Discord
   (tools/relay/). HTTPS only - the upload refuses any other kind of address (kErrBadRelay); an empty one fails with
   kErrNoRelay. Either way the CAN'T SEND REPORT box says so, as for any other failed send.
   ------------------------------------------------------------------------------------------------------------------ */
const char* const kRelayUrl = "https://kenshi-bug-relay.allscott16.workers.dev/";
/* T-1401 step 2c (owner 1784): the TEST copy of the report service (tools/relay/bug-report-test-worker.js). It checks an upload as
   the real one does and answers in the same form, but it NEVER posts to Discord. A game uses it only under the TEST-ONLY cfg setting
   bugrelay=test (or test503 / test404, which also ask it, through the form field test_status, to answer a thread upload's first tries
   with 503 or its first try with 404); no writer carries the setting, so a player's game always uses kRelayUrl. Values = CfgFields::bugRelay. */
const char* const kRelayTestUrl = "https://kenshi-bug-relay-test.allscott16.workers.dev/";
enum { kRelayReal = 0, kRelayTest = 1, kRelayTest503 = 2, kRelayTest404 = 3 };
inline const char* RelayUrlFor(int mode) { return mode == kRelayReal ? kRelayUrl : kRelayTestUrl; }
inline const char* RelayModeName(int mode)
{ return mode == kRelayTest ? "test" : mode == kRelayTest503 ? "test503" : mode == kRelayTest404 ? "test404" : "real"; }
/* T-1488 (log only): the service a send went to, by its mode alone (never its address): "local" for a test mode sent to the bench's
   local copy (the same test as RelayAddress below), else RelayModeName */
inline const char* RelayServiceName(int mode, int localPort)
{ return (mode != kRelayReal && localPort > 0 && localPort <= 65535) ? "local" : RelayModeName(mode); }
/* T-1401 step 2c (2026-11-19: nothing waits on the owner putting the test service online) - TEST ONLY: bugrelayport=<port> sends a
   test game's reports and thread uploads to the bench's LOCAL copy of the test service (tools/relay/local_test_service.mjs, which
   runs bug-report-test-worker.js itself) at http://127.0.0.1:<port>/ instead of kRelayTestUrl. Only under a test bugrelay= value:
   the real service is never redirected. Plain HTTP is allowed for this one loopback address only (RelayPlainOk); every other
   address stays HTTPS only. localPort = CfgFields::bugRelayPort (0 = absent). */
const char* const kRelayLocalHost = "127.0.0.1";
inline std::string RelayAddress(int mode, int localPort)
{
    if (mode == kRelayReal || localPort <= 0 || localPort > 65535) return RelayUrlFor(mode);
    char d[8]; int n = 0; unsigned int v = (unsigned int)localPort;
    do { d[n++] = (char)('0' + v % 10u); v /= 10u; } while (v != 0u && n < 7);
    std::string out = std::string("http://") + kRelayLocalHost + ":";
    while (n > 0) out += d[--n];
    return out + "/";
}
/* the one address a post may reach without HTTPS: the local test service (isHttp = the address is plain http://) */
inline int RelayPlainOk(int isHttp, const std::string& host) { return isHttp != 0 && host == kRelayLocalHost ? 1 : 0; }

/* ---------------------------------------------------------------------------------------------------------------------
   LIMITS
   ------------------------------------------------------------------------------------------------------------------ */
const unsigned int kDescMaxChars   = 4000;              /* the description's length, in characters (owner 371; raised from 1000 by 2149) */
const unsigned int kPackLimit      = 8000000u;          /* 372: the zip is kept under this many bytes (under 8 MB either way it is counted) */
const unsigned int kSegRaw         = 1024u * 1024u;     /* a log is compressed in segments of about this many raw bytes, cut at line ends */
const unsigned int kRawLogWindow   = 64u * 1024u * 1024u;   /* only the newest this-many bytes of a log are read: older ones could never fit */
const unsigned int kNearbyLogMax   = 1500000u;          /* a nearby game's answer (its compressed current log, the newest part) is at most this long */
const unsigned int kLogPartMax     = 48u * 1024u;       /* one LOG_PART's share of the answer - well under the LIVE envelope's 64 KB */
const unsigned int kPartGapMs      = 200;               /* an answering game sends at most one LOG_PART this often (at most about
                                                           240 KB/s) ... */
const long long    kAnswerQueueRoomBytes = 16 * 1024;   /* ... and only while its world-server link holds at most this many bytes not
                                                           yet delivered, so the answer never crowds the play that uses that link */
const unsigned int kAnswerSlotGapMs = 60000;            /* a game answers one asking slot at most once in this long */
const unsigned int kRefusalLogGapMs = 10000;            /* a refused ask is logged at most once in this long (the rest are counted) */
const unsigned int kNearbyFirstMs  = 5000;              /* a nearby game that has not started answering by then is left out */
const unsigned int kNearbyTotalMs  = 20000;             /* and none is waited for longer than this */
const unsigned int kCrashNearSec   = 600;               /* a crash file this close to an earlier launch's log's last line belongs to that launch */
const unsigned int kNameMaxBytes   = 64;                /* a nearby player's name in a bundle */
const unsigned int kAnswerQueueMax = 4;                 /* T-1401 2b: an asked game that is busy keeps at most this many asks waiting */

/* ---------------------------------------------------------------------------------------------------------------------
   THE APPROVED WORDS (build/pages/bug-report-mockup.html, owner 368; nothing about what is attached, owner 2026-10-02)
   ------------------------------------------------------------------------------------------------------------------ */
const char* const kButtonCaption   = "REPORT A BUG";    /* the pause-menu button, the title-screen button and the window's title */
const char* const kLabelText       = "WHAT HAPPENED?";
/* the title screen's note, right side (owner 425) */
const char* const kTitleNoteHead   = "SHARED WASTELANDS - EXPERIMENTAL";
const char* const kTitleNoteBody   = "Still in testing - expect bugs.\n"
                                     "Report them with REPORT A BUG: below, or Esc in multiplayer.";
const char* const kCancelCaption   = "CANCEL";
const char* const kSendCaption     = "SEND";
const char* const kPreparingLine   = "Preparing your report...";
const char* const kSentTitle       = "REPORT SENT";
const char* const kSentText        = "Thanks. Your report was sent.";
const char* const kOkCaption       = "OK";
const char* const kFailTitle       = "CAN'T SEND REPORT";
const char* const kBackCaption     = "BACK";
const char* const kTryAgainCaption = "TRY AGAIN";

/* "Sending your report... {n}%" */
inline std::string SendingLine(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    char b[64];
    std::sprintf(b, "Sending your report... %d%%", pct);
    return b;
}
/* ---------------------------------------------------------------------------------------------------------------------
   THE REPORT WINDOW'S ROWS (owner 2148: a six-row box; owner 2150: a size grip). One placement for the window's first build and
   for every size the grip gives it (bugreport.cpp LayoutWindow): WHAT HAPPENED? and the counter on the top row, CANCEL - the
   status line - SEND on the bottom row, and the text box taking all the room between them. rowH, pad and btnW are fixed when
   the window opens, so a bigger window gives its extra width and height to the box alone.
   ------------------------------------------------------------------------------------------------------------------ */
const int kTextRows = 6;    /* the box's height at the window's opening (and smallest) size, in rows (owner 2148) */
const int kGripPx   = 14;   /* the size grip's square, in the client area's bottom-right corner (owner 2150) */
struct WinRect { int l, t, w, h; };
struct WinPlaces { WinRect label, counter, text, status, cancel, send, grip; };
/* T-1631 (the tight-menus page): rowH is the panel's row - 2.25 of the font's lines (bugreport.cpp BuildWindow) - and CANCEL / SEND
   are one row tall; WHAT HAPPENED? and the counter take a line row (three quarters of a row); the box sits under it and the small
   gap (coopui::PanelGapOf) separates it from the buttons. */
inline int WinLabelH(int rowH) { return rowH - rowH / 4; }
/* The client area's height the rows need with the box kTextRows rows tall: the window's opening height, less its frame. */
inline int WinRowsH(int rowH, int pad) { return pad + WinLabelH(rowH) + rowH * kTextRows + coopui::PanelGapOf(rowH) + rowH + pad; }
inline void WinR(WinRect* r, int l, int t, int w, int h) { r->l = l; r->t = t; r->w = w > 1 ? w : 1; r->h = h > 1 ? h : 1; }
/* Fills *p (never returned by value: VS2010's /O2 wrote a returned WinPlaces with 16-byte-aligned stores into an 8-byte-aligned
   return slot, an access violation in the offline runner, 2026-12-21). */
inline void WinPlace(int clW, int clH, int rowH, int pad, int btnW, WinPlaces* p)
{
    const int innerW = clW - 2 * pad;
    const int btnH = rowH;
    const int btnY = clH - pad - btnH;               /* CANCEL / SEND keep to the bottom */
    const int textY = pad + WinLabelH(rowH);
    WinR(&p->label,   pad, pad, innerW, WinLabelH(rowH));
    WinR(&p->counter, pad, pad, innerW, WinLabelH(rowH));   /* right-aligned on the label's row: it keeps to the top right */
    WinR(&p->text,    pad, textY, innerW, btnY - coopui::PanelGapOf(rowH) - textY);
    WinR(&p->cancel,  pad, btnY, btnW, btnH);
    WinR(&p->send,    pad + innerW - btnW, btnY, btnW, btnH);
    WinR(&p->status,  pad + btnW + pad / 2, btnY, innerW - 2 * (btnW + pad / 2), btnH);   /* between CANCEL and SEND, as tall */
    WinR(&p->grip,    clW - kGripPx, clH - kGripPx, kGripPx, kGripPx);
}
inline int WinClampI(int v, int lo, int hi) { if (hi < lo) hi = lo; return v < lo ? lo : (v > hi ? hi : v); }
/* The grip's drag: the size at the press plus the pointer's move, never under the opening size (minW x minH) and never past the
   screen (roomW x roomH: from the window's top-left to the screen's right and bottom edges). */
inline void WinDragSize(int fromW, int fromH, int dx, int dy, int minW, int minH, int roomW, int roomH, int* w, int* h)
{
    *w = WinClampI(fromW + dx, minW, roomW);
    *h = WinClampI(fromH + dy, minH, roomH);
}
/* The window's size at an opening: the size kept from the last grip drag (0 x 0 = none), at least the opening size, at most the
   screen (viewW x viewH). */
inline void WinOpenSize(int keptW, int keptH, int minW, int minH, int viewW, int viewH, int* w, int* h)
{
    *w = WinClampI(keptW > 0 ? keptW : minW, minW, viewW);
    *h = WinClampI(keptH > 0 ? keptH : minH, minH, viewH);
}

/* "{n} / {kDescMaxChars}" */
inline std::string CounterText(unsigned int used)
{
    char b[48];
    std::sprintf(b, "%u / %u", used, kDescMaxChars);
    return b;
}

/* ---------------------------------------------------------------------------------------------------------------------
   THE DESCRIPTION (370, 371)
   ------------------------------------------------------------------------------------------------------------------ */
/* Characters (UTF-8 code points) in `s` - every byte that is not a continuation byte starts one. */
inline unsigned int Utf8Chars(const std::string& s)
{
    unsigned int n = 0;
    for (size_t i = 0; i < s.size(); ++i)
        if (((unsigned char)s[i] & 0xC0u) != 0x80u) ++n;
    return n;
}
/* SEND may be pressed: the description holds something other than spaces and line breaks, and is at most kDescMaxChars long. */
inline bool DescriptionSendable(const std::string& s)
{
    if (Utf8Chars(s) > kDescMaxChars) return false;
    for (size_t i = 0; i < s.size(); ++i)
    {
        const char c = s[i];
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n') return true;
    }
    return false;
}
/* The text a MyGUI edit box holds, as the player typed it: the box keeps a typed '#' as "##" and a colour as "#RRGGBB"
   (MyGUI's text tags); the first becomes '#', the second is dropped. Anything else is copied. */
inline std::string CaptionToPlain(const std::string& caption)
{
    std::string out;
    out.reserve(caption.size());
    for (size_t i = 0; i < caption.size(); ++i)
    {
        const char c = caption[i];
        if (c != '#') { out += c; continue; }
        if (i + 1 < caption.size() && caption[i + 1] == '#') { out += '#'; ++i; continue; }
        size_t k = 0;
        while (k < 6 && i + 1 + k < caption.size())
        {
            const char h = caption[i + 1 + k];
            if (!((h >= '0' && h <= '9') || (h >= 'a' && h <= 'f') || (h >= 'A' && h <= 'F'))) break;
            ++k;
        }
        if (k == 6) { i += 6; continue; }
        out += c;
    }
    return out;
}

/* ---------------------------------------------------------------------------------------------------------------------
   WHY A SEND FAILED, AND WHAT THE BOX SAYS (mock-up section 6)
   ------------------------------------------------------------------------------------------------------------------ */
enum { kFailNoInternet = 1, kFailServer = 2, kFailOther = 3 };
const int kErrNoRelay  = 1;   /* the "error {n}" of a game whose relay address is empty */
const int kErrBadRelay = 2;   /* ... or not an https address WinHTTP can read */
/* `winErr` = the WinHTTP / Windows error of a request that got no answer (0 = it got one); `httpStatus` = the answer's status
   code. A name that does not resolve or a server that cannot be reached is the player's connection; a timeout, a broken answer
   or a 5xx is the server; everything else names its number. */
inline int FailKindOf(int winErr, int httpStatus)
{
    if (winErr == 12007 || winErr == 12029) return kFailNoInternet;   /* ERROR_WINHTTP_NAME_NOT_RESOLVED, ERROR_WINHTTP_CANNOT_CONNECT */
    if (winErr == 12002 || winErr == 12030 || winErr == 12152) return kFailServer;   /* TIMEOUT, CONNECTION_ERROR, INVALID_SERVER_RESPONSE */
    if (winErr == 0 && httpStatus >= 500 && httpStatus <= 599) return kFailServer;
    return kFailOther;
}
/* The number "error {n}" shows: the Windows error when there was no answer, else the answer's status. */
inline int FailCodeOf(int winErr, int httpStatus) { return winErr != 0 ? winErr : httpStatus; }
inline std::string FailText(int kind, int code)
{
    if (kind == kFailNoInternet) return "Couldn't send your report: no internet connection.";
    if (kind == kFailServer) return "The report server isn't responding.";
    char b[96];
    std::sprintf(b, "Couldn't send your report (error %d).", code);
    return b;
}
/* THE STEP A SEND STOPPED AT. The log line of a send names the step it was in, how long the send ran and how much of the
 report was handed to Windows, so a failure can be told apart: the server never reached (finding it, connecting and the secure
 handshake all happen in one call), a hand-over cut off part-way, or no answer after it. T-1488: the bytes are counted as
 WinHttpWriteData takes them - handed to Windows, not known to have reached the service - and the line says so. */
enum { kStepOpen = 0, kStepReach = 1, kStepUpload = 2, kStepAnswer = 3, kStepRead = 4 };
inline const char* SendStepName(int step)
{
    if (step == kStepOpen) return "starting the connection library";
    if (step == kStepReach) return "reaching the server (finding it, connecting, the secure handshake)";
    if (step == kStepUpload) return "handing the report to Windows to upload";
    if (step == kStepAnswer) return "waiting for the server's answer";
    if (step == kStepRead) return "reading the server's answer";
    return "an unknown step";
}
inline std::string SendTraceText(int step, unsigned long msTotal, unsigned long msStep, unsigned long sent, unsigned long total)
{
    char b[160];
    std::sprintf(b, " after %lu ms (%lu ms in that step); %lu of %lu bytes handed to Windows", msTotal, msStep, sent, total);
    return std::string("stopped while ") + SendStepName(step) + b;
}
/* WHY A SECURE CONNECTION WAS REFUSED (decision 952 a). A send that fails with 12175 (ERROR_WINHTTP_SECURE_FAILURE) logs the
 reasons WinHTTP gave in its secure-failure flags (WINHTTP_CALLBACK_STATUS_FLAG_*; values as winhttp.h, SDK 7.1 and 10.0.26100):
 each set bit in plain words, an unknown bit as hex, no bit as "no reason given". Log only: the box and FailKindOf stay. */
inline std::string SecureFailureText(unsigned long flags)
{
    static const struct { unsigned long bit; const char* why; } kWhy[] = {
        { 0x00000001ul, "the certificate's revocation could not be checked" },   /* CERT_REV_FAILED */
        { 0x00000002ul, "the certificate is invalid" },                          /* INVALID_CERT */
        { 0x00000004ul, "the certificate was revoked" },                         /* CERT_REVOKED */
        { 0x00000008ul, "the certificate authority is not trusted" },            /* INVALID_CA */
        { 0x00000010ul, "the certificate is for another name" },                /* CERT_CN_INVALID */
        { 0x00000020ul, "the certificate is expired or not yet valid" },         /* CERT_DATE_INVALID */
        { 0x00000040ul, "the certificate is not meant for this use" },           /* CERT_WRONG_USAGE */
        { 0x80000000ul, "the secure channel failed" },                           /* SECURITY_CHANNEL_ERROR */
    };
    std::string out;
    unsigned long left = flags & 0xFFFFFFFFul;
    for (size_t i = 0; i < sizeof(kWhy) / sizeof(kWhy[0]); ++i)
        if (left & kWhy[i].bit) { if (!out.empty()) out += "; "; out += kWhy[i].why; left &= ~kWhy[i].bit; }
    char b[48];
    if (left != 0) { std::sprintf(b, "unknown reason 0x%lx", left); if (!out.empty()) out += "; "; out += b; }
    if (out.empty()) out = "no reason given";
    std::sprintf(b, " (flags 0x%lx)", flags & 0xFFFFFFFFul);
    return "secure connection refused: " + out + b;
}
inline bool SendSucceeded(int winErr, int httpStatus) { return winErr == 0 && httpStatus >= 200 && httpStatus <= 299; }
/* T-1401 step 2c (owner 1784, F1277 design a). THE SERVICE'S ANSWER names the Discord post (thread) the upload opened or joined:
   'sent thread=<id>' - <id> 1 to 20 decimal digits, not 0, at most 2^64-1, ended by anything that is not a digit (the test
   service adds the sizes it received after a space). Any other answer - the plain 'sent' of the service before step 2c - names
   none: 0. */
inline unsigned long long ThreadOfReply(const std::string& body)
{
    const std::string head = "sent thread=";
    if (body.compare(0, head.size(), head) != 0) return 0;
    unsigned long long v = 0;
    size_t i = head.size(), digits = 0;
    for (; i < body.size() && body[i] >= '0' && body[i] <= '9'; ++i, ++digits)
    {
        const unsigned int d = (unsigned int)(body[i] - '0');
        if (digits >= 20 || v > (18446744073709551615ull - d) / 10ull) return 0;   /* too long for a 64-bit id */
        v = v * 10ull + d;
    }
    return digits == 0 ? 0 : v;
}
/* The answer as one short log-safe line: at most 160 characters, line ends and other control bytes as spaces. */
inline std::string ReplyForLog(const std::string& body)
{
    std::string o = body.substr(0, body.size() > 160 ? 160 : body.size());
    for (size_t i = 0; i < o.size(); ++i) if ((unsigned char)o[i] < 0x20 || o[i] == 0x7F) o[i] = ' ';
    while (!o.empty() && o[o.size() - 1] == ' ') o.erase(o.size() - 1);
    return o;
}
/* A FRIEND'S UPLOAD INTO THE THREAD and its retries: the service answers 503 (and passes on Discord's 429 as 503) with Retry-After
   when Discord asks it to slow down; the upload then waits that long (kRetryAfterDefaultSec when none is given, at most
   kRetryAfterMaxSec) plus up to kRetryJitterMs, so friends that were told at once do not all try again at once - at most
   kThreadUploadTries tries in all. 404 = the thread is gone: no retry and never a new post. Anything else ends it. */
const unsigned int kThreadUploadTries = 4, kRetryAfterDefaultSec = 5, kRetryAfterMaxSec = 60, kRetryJitterMs = 2000;
enum { kUpDone = 0, kUpRetry = 1, kUpGiveUp = 2, kUpThreadGone = 3 };
inline int ThreadUploadNext(int winErr, int httpStatus, unsigned int triesDone)
{
    if (SendSucceeded(winErr, httpStatus)) return kUpDone;
    if (winErr == 0 && httpStatus == 404) return kUpThreadGone;
    if (winErr == 0 && (httpStatus == 503 || httpStatus == 429)) return triesDone < kThreadUploadTries ? kUpRetry : kUpGiveUp;
    return kUpGiveUp;
}
/* TEST ONLY: the test_status field a thread upload's try `tryNo` (1-based) carries - only on the test service: bugrelay=test503 asks
   for 503 on tries 1 and 2 (the retry is seen, try 3 lands), test404 for 404 on try 1 (thread gone); 0 = none. */
inline const char* TestStatusFor(int relayMode, unsigned int tryNo)
{
    if (relayMode == kRelayTest503 && tryNo >= 1 && tryNo <= 2) return "503";
    if (relayMode == kRelayTest404 && tryNo == 1) return "404";
    return 0;
}
/* The wait before the next try, in ms: Retry-After (seconds; 0 or less = none given) capped, plus jitterRand % (kRetryJitterMs + 1). */
inline unsigned int RetryWaitMs(int retryAfterSec, unsigned int jitterRand)
{
    unsigned int s = retryAfterSec <= 0 ? kRetryAfterDefaultSec : (unsigned int)retryAfterSec;
    if (s > kRetryAfterMaxSec) s = kRetryAfterMaxSec;
    return s * 1000u + jitterRand % (kRetryJitterMs + 1u);
}
/* Run T2569 (2026-11-19): the service's Retry-After header, as WinHTTP gives its text - the game reads it as text because WinHTTP
   refuses WINHTTP_QUERY_FLAG_NUMBER for this header (error 12154, ERROR_WINHTTP_INVALID_QUERY_REQUEST: it may be a date). Seconds
   (digits, spaces around allowed) capped at 3600; anything else (a date, a sign, empty) = 0 = none given (RetryWaitMs then waits
   kRetryAfterDefaultSec). */
inline int RetryAfterSeconds(const std::string& v)
{
    size_t a = 0, b = v.size();
    while (a < b && (v[a] == ' ' || v[a] == '\t')) ++a;
    while (b > a && (v[b - 1] == ' ' || v[b - 1] == '\t' || v[b - 1] == '\0')) --b;
    if (a == b) return 0;
    unsigned long n = 0;
    for (size_t i = a; i < b; ++i)
    {
        if (v[i] < '0' || v[i] > '9') return 0;
        n = n * 10ul + (unsigned long)(v[i] - '0');
        if (n > 3600ul) n = 3600ul;
    }
    return (int)n;
}
/* THE RETRY LOOP ITSELF (F1287 review): the friend's worker (bugreport.cpp ThreadUploadRun) runs exactly this loop, with a
   ThreadUploadIo that posts by WinHTTP, logs each try and sleeps; the offline suite runs it with a scripted one. One try's outcome:
   posted = PostTo's 1 (sent), relayErr = the address was refused before any post, winErr = no answer, status = the HTTP status,
   retryAfterSec = the answer's Retry-After (0 = none). */
struct ThreadTry
{
    int posted, relayErr, winErr, status, retryAfterSec;
    ThreadTry() : posted(0), relayErr(0), winErr(0), status(0), retryAfterSec(0) {}
};
struct ThreadUploadIo
{
    virtual ~ThreadUploadIo() {}
    virtual ThreadTry Try(unsigned int tryNo) = 0;                        /* post try `tryNo` (1-based) and log it */
    virtual void Wait(unsigned int ms, const ThreadTry& last) = 0;        /* log the wait and sleep `ms` */
    virtual unsigned int Jitter() = 0;                                    /* a random number for RetryWaitMs */
};
/* kUpDone / kUpThreadGone / kUpGiveUp; *triesOut = the tries made. A refused address ends it at once; 503 / 429 wait
   RetryWaitMs(Retry-After, jitter) and try again, at most kThreadUploadTries tries in all (ThreadUploadNext). */
inline int ThreadUploadLoop(ThreadUploadIo& io, unsigned int* triesOut)
{
    int outcome = kUpGiveUp;
    unsigned int tries = 0;
    for (unsigned int tryNo = 1; tryNo <= kThreadUploadTries; ++tryNo)
    {
        tries = tryNo;
        const ThreadTry o = io.Try(tryNo);
        const int next = o.posted ? kUpDone : (o.relayErr != 0 ? kUpGiveUp : ThreadUploadNext(o.winErr, o.status, tryNo));
        if (next == kUpRetry) { io.Wait(RetryWaitMs(o.retryAfterSec, io.Jitter()), o); continue; }
        outcome = next;
        break;
    }
    if (triesOut != 0) *triesOut = tries;
    return outcome;
}
/* A SECOND LOG_THREAD WHILE AN UPLOAD RUNS (F1287 review): it is accepted (the accept rule decides at its arrival) and waits its
   turn - at most kThreadQueueMax wait; one more is not uploaded (log line). Started at once when no upload runs and none waits. */
const unsigned int kThreadQueueMax = 4;
enum { kThrQStartNow = 0, kThrQWait = 1, kThrQFull = 2 };
inline int ThreadQueueDecide(bool uploadRunning, size_t waiting)
{
    if (!uploadRunning && waiting == 0) return kThrQStartNow;
    return waiting < kThreadQueueMax ? kThrQWait : kThrQFull;
}

/* ---------------------------------------------------------------------------------------------------------------------
   THE LOG SCRUB (365). Every IPv4 and IPv6 address in a log becomes a tag that says only what kind it was:
     [lan-ip]  10/8, 172.16/12, 192.168/16, 169.254/16, 100.64/10      [ip]  any other IPv4      [ip6]  any IPv6
   Loopback (127/8, ::1), unspecified (0.0.0.0, ::) and broadcast (255.255.255.255) identify nobody and stay as written. A port
   after an address stays; player names stay (365). An IPv4 is four dot-separated numbers 0-255 of 1-3 digits, with no digit or
   digit-dot before it and no digit or dot-digit after it (a version "1.0.68" has three parts and stays). An IPv6 is a run of hex digits and colons with nothing
   alphanumeric around it, of up to 8 groups of 1-4 hex digits, with "::" or exactly 8 groups (a time "12:34:56" and a C++
   name "std::string" stay), holding at least one decimal digit ("Bed::Add" stays), optionally ending in an IPv4.
   In the same pass every PLAYER IDENTITY CODE is cut short. The code is 32 hex characters (areaclaim.h PlayerIdOk) and is the
   only thing the world server knows a player by, so a report that carried it whole would let whoever reads the report join
   as that player. A run of exactly kIdHexLen characters 0-9 a-f A-F with no such character on either side keeps its first
   kIdKeepChars and gains "..." - the form the game's own log lines already use (playerid 0123abcd...), so lines about one
   player can still be matched. A longer or shorter hex run (a hash, a dump, an address) is something else and stays whole.
   ------------------------------------------------------------------------------------------------------------------ */
inline bool IsDigitC(char c) { return c >= '0' && c <= '9'; }
inline bool IsHexC(char c) { return IsDigitC(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'); }
inline bool IsWordC(char c) { return IsHexC(c) || (c >= 'g' && c <= 'z') || (c >= 'G' && c <= 'Z') || c == '_'; }

/* An IPv4 starting exactly at s[i]: its length and its four numbers, or 0. */
inline size_t Ipv4At(const std::string& s, size_t i, unsigned int oct[4])
{
    size_t j = i;
    for (int k = 0; k < 4; ++k)
    {
        if (k > 0) { if (j >= s.size() || s[j] != '.') return 0; ++j; }
        size_t d = 0; unsigned int v = 0;
        while (j < s.size() && IsDigitC(s[j]) && d < 4) { v = v * 10u + (unsigned int)(s[j] - '0'); ++j; ++d; }
        if (d == 0 || d > 3 || v > 255u) return 0;
        oct[k] = v;
    }
    if (j < s.size() && IsDigitC(s[j])) return 0;
    if (j + 1 < s.size() && s[j] == '.' && IsDigitC(s[j + 1])) return 0;   /* a fifth part: a version or a number list */
    return j - i;
}
inline const char* Ipv4Tag(const unsigned int o[4])
{
    if (o[0] == 127u) return 0;
    if (o[0] == 0u && o[1] == 0u && o[2] == 0u && o[3] == 0u) return 0;
    if (o[0] == 255u && o[1] == 255u && o[2] == 255u && o[3] == 255u) return 0;
    if (o[0] == 10u || (o[0] == 172u && o[1] >= 16u && o[1] <= 31u) || (o[0] == 192u && o[1] == 168u)
        || (o[0] == 169u && o[1] == 254u) || (o[0] == 100u && o[1] >= 64u && o[1] <= 127u)) return "[lan-ip]";
    return "[ip]";
}
/* An IPv6 starting exactly at s[i]: its length, or 0. *keep = loopback or unspecified (written as it is). */
inline size_t Ipv6At(const std::string& s, size_t i, bool* keep)
{
    *keep = false;
    size_t j = i;
    while (j < s.size() && j - i < 46 && (IsHexC(s[j]) || s[j] == ':')) ++j;
    size_t end = j;
    /* an IPv4 tail ("::ffff:1.2.3.4"): the last group is read as an IPv4 instead */
    bool v4tail = false;
    if (j + 1 < s.size() && s[j] == '.' && IsDigitC(s[j + 1]))
    {
        size_t g = j;
        while (g > i && s[g - 1] != ':') --g;
        unsigned int o[4];
        const size_t n4 = (g > i) ? Ipv4At(s, g, o) : 0;
        if (n4 == 0) return 0;
        end = g + n4;
        j = g;   /* the hex part ends before the IPv4 */
        v4tail = true;
    }
    else if (end < s.size() && IsWordC(s[end])) return 0;
    const std::string h = s.substr(i, j - i);
    int colons = 0, groups = 0, doubles = 0, digits = 0, decimals = 0, run = 0;
    for (size_t k = 0; k < h.size(); ++k)
    {
        if (h[k] == ':')
        {
            ++colons;
            if (k + 1 < h.size() && h[k + 1] == ':') ++doubles;
            if (run > 0) ++groups;
            run = 0;
            continue;
        }
        ++digits; ++run;
        if (IsDigitC(h[k])) ++decimals;
        if (run > 4) return 0;
    }
    if (run > 0) ++groups;
    if (v4tail) groups += 2;   /* an IPv4 tail stands for two groups */
    if (doubles > 1) return 0;
    if (colons > 7 + (doubles ? 1 : 0)) return 0;
    if (doubles == 0 && (groups != 8 || colons != (v4tail ? 6 : 7))) return 0;
    if (doubles == 1 && groups > 7) return 0;
    if (colons < 2) return 0;
    if (decimals == 0 && !v4tail && digits != 0) return 0;   /* hex letters only ("Bed::Add") is a name, not an address */
    /* no stray single colon at either end ("::" may start or end it) */
    if (!h.empty() && h[0] == ':' && !(h.size() > 1 && h[1] == ':')) return 0;
    if (!v4tail && !h.empty() && h[h.size() - 1] == ':' && !(h.size() > 1 && h[h.size() - 2] == ':')) return 0;
    if (!v4tail && (h == "::" || h == "::1")) *keep = true;
    if (digits == 0 && !v4tail) *keep = true;
    return end - i;
}
const size_t kIdHexLen = 32, kIdKeepChars = 8;
/* An identity code starting exactly at s[i] (no hex character before it, exactly kIdHexLen of them, none after): its length,
   or 0. */
inline size_t IdCodeAt(const std::string& s, size_t i)
{
    if (i > 0 && IsHexC(s[i - 1])) return 0;
    size_t j = i;
    while (j < s.size() && IsHexC(s[j]) && j - i <= kIdHexLen) ++j;
    return (j - i == kIdHexLen) ? kIdHexLen : 0;
}
/* `in` with every address replaced and every identity code cut; returns how many addresses were replaced, and adds the codes
   cut to *idsCut (may be 0). */
inline size_t ScrubIps(const std::string& in, std::string* out, size_t* idsCut = 0)
{
    out->clear();
    out->reserve(in.size());
    size_t count = 0, i = 0;
    while (i < in.size())
    {
        const char c = in[i];
        const char prev = i > 0 ? in[i - 1] : ' ';
        if (IsHexC(c) && !IsHexC(prev))
        {
            const size_t n = IdCodeAt(in, i);
            if (n != 0)
            {
                out->append(in, i, kIdKeepChars);
                *out += "...";
                if (idsCut != 0) ++*idsCut;
                i += n;
                continue;
            }
        }
        if (IsDigitC(c) && !IsDigitC(prev) && !(prev == '.' && i >= 2 && IsDigitC(in[i - 2])))
        {
            unsigned int o[4];
            const size_t n = Ipv4At(in, i, o);
            if (n != 0)
            {
                const char* tag = Ipv4Tag(o);
                if (tag != 0) { *out += tag; ++count; } else out->append(in, i, n);
                i += n;
                continue;
            }
        }
        if ((IsHexC(c) || c == ':') && !IsWordC(prev) && prev != ':' && prev != '.')
        {
            bool keep = false;
            const size_t n = Ipv6At(in, i, &keep);
            if (n != 0)
            {
                if (keep) out->append(in, i, n); else { *out += "[ip6]"; ++count; }
                i += n;
                continue;
            }
        }
        *out += c;
        ++i;
    }
    return count;
}

/* ---------------------------------------------------------------------------------------------------------------------
   FOLDER PATHS IN A LOG. A Windows folder path holds the user's Windows name, often his real one: every log loses it before it is
   packed, on the same pass as the addresses (ScrubLog).
     - the folder after "Users" becomes [user]: C:\Users\Name With Spaces\.., C:/Users/.., any drive letter, \\server\share\Users\..,
       /c/Users/.., doubled separators, and a line that ends at the name. With no separator after the name the whole rest up to a
       character no folder name may hold (or the line's end) goes, as nothing tells where a name with spaces ends;
     - so does the folder before "AppData\Local", "AppData\LocalLow" and "AppData\Roaming", wherever the profile lies;
     - each folder the caller names (ScrubWords) becomes its own tag, whatever its letter case and its separators.
   Kept: Public and Default (nobody's name), an environment variable's own text (%USERPROFILE%), and "/users/" with neither a drive nor
   a server before it (a web address, a list of words). A replacement is at most a few times as long as the shortest text it can
   replace, so a text grows by a fixed factor at most; every character is looked at a fixed number of times.
   ------------------------------------------------------------------------------------------------------------------ */
const char* const kUserTag = "[user]";
const char* const kUserFolderTag = "[user folder]";
const char* const kWorldFolderTag = "[world folder]";
const size_t kPathBackMax = 260;   /* how far back a folder or a server name is looked for */
inline bool IsSepC(char c) { return c == '\\' || c == '/'; }
inline char LowC(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
inline bool IsLetterC(char c) { const char l = LowC(c); return l >= 'a' && l <= 'z'; }
/* a character no file name may hold (a separator is asked for apart) */
inline bool IsNameStopC(char c)
{
    return (unsigned char)c < 0x20 || c == '"' || c == '<' || c == '>' || c == '|' || c == '*' || c == '?' || c == ':';
}
/* the first character past the separators that start at i (i itself when there is none) */
inline size_t SepRun(const std::string& s, size_t i) { while (i < s.size() && IsSepC(s[i])) ++i; return i; }
/* `low` (lower case) stands at i, in any letter case */
inline bool TextAtCi(const std::string& s, size_t i, const char* low)
{
    size_t k = 0;
    for (; low[k] != 0; ++k) if (i + k >= s.size() || LowC(s[i + k]) != low[k]) return false;
    return true;
}
/* Folder `f` (no separator at its end) stands at i, any run of separators matching any other, and ends there: its length, or 0. */
inline size_t FolderAt(const std::string& s, size_t i, const std::string& f)
{
    size_t j = i, k = 0;
    while (k < f.size())
    {
        if (IsSepC(f[k]))
        {
            if (j >= s.size() || !IsSepC(s[j])) return 0;
            j = SepRun(s, j);
            k = SepRun(f, k);
            continue;
        }
        if (j >= s.size() || LowC(s[j]) != LowC(f[k])) return 0;
        ++j; ++k;
    }
    if (j < s.size() && (IsWordC(s[j]) || s[j] == '-' || (unsigned char)s[j] >= 0x80)) return 0;   /* a longer name */
    if (j + 1 < s.size() && s[j] == '.' && IsWordC(s[j + 1])) return 0;
    return j - i;
}
/* The separators at i belong to a folder path: a backslash always does, a slash only behind a drive ("C:", "/c") or a server
   ("//server/share", "//server"). */
inline bool FolderPathAt(const std::string& s, size_t i)
{
    if (s[i] == '\\') return true;
    if (i >= 2 && s[i - 1] == ':' && IsLetterC(s[i - 2]) && (i < 3 || !IsWordC(s[i - 3]))) return true;
    if (i >= 2 && IsLetterC(s[i - 1]) && IsSepC(s[i - 2]) && (i < 3 || (!IsWordC(s[i - 3]) && !IsSepC(s[i - 3])))) return true;
    size_t j = i;
    for (int part = 0; part < 2; ++part)
    {
        const size_t end = j;
        while (j > 0 && end - j < kPathBackMax && !IsSepC(s[j - 1]) && !IsNameStopC(s[j - 1])) --j;
        if (j == end || j == 0 || !IsSepC(s[j - 1])) return false;
        if (j >= 2 && IsSepC(s[j - 2])) return j < 3 || s[j - 3] != ':';   /* "//server": not a web address's "://" */
        --j;
    }
    return false;
}
/* Where the user's folder name that starts at i ends. */
inline size_t UserNameEnd(const std::string& s, size_t i)
{
    size_t j = i;
    while (j < s.size() && !IsSepC(s[j]) && !IsNameStopC(s[j])) ++j;
    if (j < s.size() && IsSepC(s[j])) return j;
    while (j > i && std::strchr(" '),.;]", s[j - 1]) != 0) --j;   /* what closes the sentence, not the name */
    return j;
}
inline bool NobodysProfile(const std::string& s, size_t i, size_t end)
{
    const size_t n = end - i;
    return (n == 6 && TextAtCi(s, i, "public")) || (n == 7 && TextAtCi(s, i, "default"));
}
/* The folder just before "AppData" (the text copied so far ends with it and its separators) is a profile: it becomes the tag. */
inline bool TagBeforeAppData(std::string* out)
{
    size_t end = out->size();
    if (end == 0) return false;
    size_t j = end;
    while (j > 0 && end - j < kPathBackMax && !IsSepC((*out)[j - 1]) && !IsNameStopC((*out)[j - 1])) --j;
    if (j == 0 || !IsSepC((*out)[j - 1]))   /* a path with no folder before the name: the name's last word */
    {
        size_t w = end;
        while (w > j && (*out)[w - 1] != ' ') --w;
        j = w;
    }
    if (j == end) return false;
    const char c = (*out)[j];
    if (c == '%' || c == '[' || c == '.') return false;   /* a variable, a tag, ".." */
    if (NobodysProfile(*out, j, end)) return false;
    out->resize(j);
    *out += kUserTag;
    return true;
}
/* The folders a program knows it must not tell: each one's text (no separator at its end) and the tag that stands for it, the longest
   first, so a folder inside another one is found by its own tag. */
struct ScrubWords
{
    std::vector<std::pair<std::string, std::string> > folders;
    /* false = not a folder under a drive or on a server (a bare drive, a relative name, "") - nothing is added */
    bool Add(const std::string& folder, const char* tag)
    {
        std::string f = folder;
        while (!f.empty() && IsSepC(f[f.size() - 1])) f.erase(f.size() - 1);
        const bool drive = f.size() >= 4 && IsLetterC(f[0]) && f[1] == ':' && IsSepC(f[2]);
        const bool server = f.size() >= 5 && IsSepC(f[0]) && IsSepC(f[1]);
        if (!drive && !server) return false;
        size_t at = 0;
        for (; at < folders.size() && folders[at].first.size() >= f.size(); ++at) if (folders[at].first == f) return true;
        folders.insert(folders.begin() + (long)at, std::make_pair(f, std::string(tag)));
        return true;
    }
    /* a profile folder (%USERPROFILE%, %LOCALAPPDATA%): named only when its own text does not already show it to ScrubPaths */
    void AddProfile(const std::string& folder);
};
/* `in` with every such folder replaced; how many were. */
inline size_t ScrubPaths(const std::string& in, const ScrubWords* words, std::string* out)
{
    out->clear();
    out->reserve(in.size() + in.size() / 32 + 64);
    const size_t named = words != 0 ? words->folders.size() : 0;
    size_t count = 0, i = 0;
    while (i < in.size())
    {
        if (named != 0 && (i == 0 || !IsWordC(in[i - 1])))
        {
            size_t n = 0, k = 0;
            for (; k < named && n == 0; ++k) n = FolderAt(in, i, words->folders[k].first);
            if (n != 0) { *out += words->folders[k - 1].second; i += n; ++count; continue; }
        }
        if (!IsSepC(in[i])) { *out += in[i]; ++i; continue; }
        const size_t a = SepRun(in, i);
        if (TextAtCi(in, a, "users") && a + 5 < in.size() && IsSepC(in[a + 5]) && FolderPathAt(in, i))
        {
            const size_t name = SepRun(in, a + 5), end = UserNameEnd(in, name);
            out->append(in, i, name - i);
            i = name;
            if (end > name && !NobodysProfile(in, name, end) && !TextAtCi(in, name, kUserTag)) { *out += kUserTag; i = end; ++count; }
            continue;
        }
        if (TextAtCi(in, a, "appdata") && a + 7 < in.size() && IsSepC(in[a + 7]))
        {
            const size_t b = SepRun(in, a + 7);
            if ((TextAtCi(in, b, "local") || TextAtCi(in, b, "roaming")) && TagBeforeAppData(out)) ++count;
        }
        out->append(in, i, a - i);
        i = a;
    }
    return count;
}
inline void ScrubWords::AddProfile(const std::string& folder)
{
    std::string clean;
    if (ScrubPaths(folder, 0, &clean) == 0) Add(folder, kUserFolderTag);
}
/* THE SCRUB EVERY LOG GETS BEFORE IT IS PACKED: folder paths, then addresses and identity codes (ScrubIps, whose counts it gives). */
inline size_t ScrubLog(const std::string& in, const ScrubWords* words, std::string* out, size_t* idsCut = 0)
{
    std::string noPaths;
    ScrubPaths(in, words, &noPaths);
    return ScrubIps(noPaths, out, idsCut);
}

/* ---------------------------------------------------------------------------------------------------------------------
   CRC-32 OF A JOINED BUFFER (zlib's crc32_combine): the CRC of A followed by B from crc(A), crc(B) and B's length, so a log
   cut at a segment boundary gets its zip CRC from the kept segments' own CRCs.
   ------------------------------------------------------------------------------------------------------------------ */
inline unsigned int Gf2Times(const unsigned int* mat, unsigned int vec)
{
    unsigned int sum = 0;
    for (int i = 0; vec != 0; ++i, vec >>= 1) if (vec & 1u) sum ^= mat[i];
    return sum;
}
inline void Gf2Square(unsigned int* square, const unsigned int* mat)
{
    for (int n = 0; n < 32; ++n) square[n] = Gf2Times(mat, mat[n]);
}
inline unsigned int Crc32Combine(unsigned int crc1, unsigned int crc2, unsigned long long len2)
{
    if (len2 == 0) return crc1;
    unsigned int even[32], odd[32];
    odd[0] = 0xEDB88320u;
    unsigned int row = 1;
    for (int n = 1; n < 32; ++n) { odd[n] = row; row <<= 1; }
    Gf2Square(even, odd);
    Gf2Square(odd, even);
    do
    {
        Gf2Square(even, odd);
        if (len2 & 1u) crc1 = Gf2Times(even, crc1);
        len2 >>= 1;
        if (len2 == 0) break;
        Gf2Square(odd, even);
        if (len2 & 1u) crc1 = Gf2Times(odd, crc1);
        len2 >>= 1;
    } while (len2 != 0);
    return crc1 ^ crc2;
}

/* ---------------------------------------------------------------------------------------------------------------------
   THE COMPRESSOR: raw DEFLATE with the fixed Huffman codes (RFC 1951 3.2.6) and greedy LZ77 over a 32 KB window. One
   segment = one block of codes, then an empty stored block (the "sync flush" 00 00 FF FF), so it ends byte-aligned and
   refers to nothing before it: segments can be dropped from the front and the rest joined. A stream is any run of
   segments followed by kFinalBlock.
   ------------------------------------------------------------------------------------------------------------------ */
const unsigned char kFinalBlock[2] = { 0x03, 0x00 };   /* a last fixed-code block holding only its end code */

struct BitOut
{
    std::vector<unsigned char>* out;
    unsigned int acc;
    int n;
    explicit BitOut(std::vector<unsigned char>* o) : out(o), acc(0), n(0) {}
    void Put(unsigned int v, int bits)   /* bits <= 16, least significant first */
    {
        acc |= v << n;
        n += bits;
        while (n >= 8) { out->push_back((unsigned char)(acc & 0xFFu)); acc >>= 8; n -= 8; }
    }
    void Align() { if (n > 0) { out->push_back((unsigned char)(acc & 0xFFu)); acc = 0; n = 0; } }
};
inline unsigned int Reverse(unsigned int code, int bits)
{
    unsigned int r = 0;
    for (int k = 0; k < bits; ++k) { r = (r << 1) | (code & 1u); code >>= 1; }
    return r;
}
/* one literal / length symbol (0..285) in its fixed code */
inline void PutLitLen(BitOut* b, unsigned int sym)
{
    if (sym <= 143u)      b->Put(Reverse(0x30u + sym, 8), 8);
    else if (sym <= 255u) b->Put(Reverse(0x190u + (sym - 144u), 9), 9);
    else if (sym <= 279u) b->Put(Reverse(sym - 256u, 7), 7);
    else                  b->Put(Reverse(0xC0u + (sym - 280u), 8), 8);
}
inline void PutMatch(BitOut* b, unsigned int len, unsigned int dist)
{
    static const unsigned short kLenBase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const unsigned char  kLenExtra[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const unsigned short kDistBase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,
                                                  4097,6145,8193,12289,16385,24577 };
    static const unsigned char  kDistExtra[30] = { 0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13 };
    int li = 28;
    while (li > 0 && kLenBase[li] > len) --li;
    PutLitLen(b, 257u + (unsigned int)li);
    if (kLenExtra[li] != 0) b->Put(len - kLenBase[li], kLenExtra[li]);
    int di = 29;
    while (di > 0 && kDistBase[di] > dist) --di;
    b->Put(Reverse((unsigned int)di, 5), 5);
    if (kDistExtra[di] != 0) b->Put(dist - kDistBase[di], kDistExtra[di]);
}
/* `n` raw bytes as one independent segment, appended to *out. */
inline void CompressSegment(const unsigned char* p, size_t n, std::vector<unsigned char>* out)
{
    const int kWin = 32768, kHashBits = 15, kChainMax = 48;
    const unsigned int kHashMask = (1u << kHashBits) - 1u;
    std::vector<int> head(1u << kHashBits, -1);
    std::vector<int> prev((size_t)kWin, -1);
    BitOut b(out);
    b.Put(0, 1);   /* not the last block */
    b.Put(1, 2);   /* fixed codes */
    size_t i = 0;
    while (i < n)
    {
        unsigned int bestLen = 0, bestDist = 0;
        if (i + 2 < n)
        {
            const unsigned int h = (((unsigned int)p[i] << 10) ^ ((unsigned int)p[i + 1] << 5) ^ (unsigned int)p[i + 2]) & kHashMask;
            int j = head[h];
            int chain = 0;
            const size_t maxLen = (n - i) < 258u ? (n - i) : 258u;
            while (j >= 0 && (int)(i - (size_t)j) <= kWin && chain < kChainMax)
            {
                if (p[(size_t)j + bestLen] == p[i + bestLen])
                {
                    size_t l = 0;
                    while (l < maxLen && p[(size_t)j + l] == p[i + l]) ++l;
                    if (l > bestLen) { bestLen = (unsigned int)l; bestDist = (unsigned int)(i - (size_t)j); if (l == maxLen) break; }
                }
                const int nx = prev[(size_t)j & (size_t)(kWin - 1)];
                if (nx >= j) break;
                j = nx;
                ++chain;
            }
            prev[i & (size_t)(kWin - 1)] = head[h];
            head[h] = (int)i;
        }
        if (bestLen >= 3)
        {
            PutMatch(&b, bestLen, bestDist);
            for (size_t k = 1; k < bestLen; ++k)
            {
                const size_t q = i + k;
                if (q + 2 >= n) break;
                const unsigned int h2 = (((unsigned int)p[q] << 10) ^ ((unsigned int)p[q + 1] << 5) ^ (unsigned int)p[q + 2]) & kHashMask;
                prev[q & (size_t)(kWin - 1)] = head[h2];
                head[h2] = (int)q;
            }
            i += bestLen;
        }
        else
        {
            PutLitLen(&b, p[i]);
            ++i;
        }
    }
    PutLitLen(&b, 256u);   /* end of block */
    b.Put(0, 1);           /* an empty stored block, not the last: the segment ends byte-aligned */
    b.Put(0, 2);
    b.Align();
    out->push_back(0x00); out->push_back(0x00); out->push_back(0xFF); out->push_back(0xFF);
}

/* Where each segment of `n` raw bytes ends: at the first line end at or after `target` bytes into it (the '\n' kept in it),
   or at `n`; a line longer than 2 x target is cut at 2 x target. */
inline std::vector<size_t> SegmentEnds(const char* p, size_t n, size_t target)
{
    std::vector<size_t> ends;
    if (target == 0) target = 1;
    size_t start = 0;
    while (start < n)
    {
        size_t e = start + target;
        if (e >= n) { ends.push_back(n); break; }
        const size_t hard = (start + 2 * target < n) ? start + 2 * target : n;
        while (e < hard && p[e - 1] != '\n') ++e;
        ends.push_back(e);
        start = e;
    }
    return ends;
}
/* Where the read of a log of `size` bytes starts: 0, or - when it is longer than `window` - the byte after the first line end
   past size - window (`p` = the bytes from size - window on, `pn` of them). Returns the offset INTO p. */
inline size_t WindowStart(const char* p, size_t pn)
{
    for (size_t i = 0; i < pn; ++i) if (p[i] == '\n') return i + 1;
    return pn;
}

/* Where the read of a file of `size` bytes begins when only its newest `window` bytes are wanted. */
inline unsigned long long TailStart(unsigned long long size, unsigned long long window) { return size > window ? size - window : 0; }

/* ---------------------------------------------------------------------------------------------------------------------
   A LOG, COMPRESSED: its segments (oldest first) and what was left out before the first one.
   ------------------------------------------------------------------------------------------------------------------ */
struct Seg
{
    unsigned int rawLen, crc;
    std::vector<unsigned char> bytes;
    Seg() : rawLen(0), crc(0) {}
};
struct LogPack
{
    unsigned long long rawTotal;      /* the file's size when it was read */
    unsigned long long rawDropped;    /* bytes at its start that are in no segment (the read window, a cap, the budget) */
    unsigned int ipsScrubbed;
    std::vector<Seg> segs;
    LogPack() : rawTotal(0), rawDropped(0), ipsScrubbed(0) {}
};
/* A log's text as it was read, appended to pack->segs: cut into segments at line ends (SegmentEnds, kSegRaw), each one
   scrubbed (ScrubLog - a segment ends at a line end, so no address and no path is split) and compressed on its own. `stop` (may
   be 0) is read before each segment: non-zero stops the work and returns false. `words` (may be 0): the folders this program names. */
inline bool PackLog(const std::string& raw, LogPack* pack, const volatile long* stop, const ScrubWords* words = 0)
{
    if (raw.empty()) return true;
    const std::vector<size_t> ends = SegmentEnds(raw.data(), raw.size(), kSegRaw);
    size_t start = 0;
    std::string clean;
    for (size_t k = 0; k < ends.size(); ++k)
    {
        if (stop != 0 && *stop != 0) return false;
        pack->ipsScrubbed += (unsigned int)ScrubLog(raw.substr(start, ends[k] - start), words, &clean);
        Seg s;
        s.rawLen = (unsigned int)clean.size();
        s.crc = coopstore::Crc32(clean.data(), clean.size());
        CompressSegment((const unsigned char*)clean.data(), clean.size(), &s.bytes);
        pack->segs.push_back(s);
        start = ends[k];
    }
    return true;
}
/* As PackLog, newest segment first and only as far back as fits in `cap` compressed bytes (with kFinalBlock); the older
   segments are never compressed, and their raw bytes count in rawDropped. A nearby game's answer uses it, so a long log costs no
   more work than the part that is sent. `words` and `stop` as PackLog's; false = stopped, nothing added to the pack. */
inline bool PackLogNewest(const std::string& raw, LogPack* pack, unsigned long long cap, const ScrubWords* words = 0, const volatile long* stop = 0)
{
    if (raw.empty()) return true;
    const std::vector<size_t> ends = SegmentEnds(raw.data(), raw.size(), kSegRaw);
    std::vector<Seg> newest;
    unsigned long long used = sizeof(kFinalBlock);
    std::string clean;
    unsigned int ipsAll = 0;
    size_t k = ends.size();
    while (k > 0)
    {
        if (stop != 0 && *stop != 0) return false;
        const size_t start = k >= 2 ? ends[k - 2] : 0;
        const size_t ips = ScrubLog(raw.substr(start, ends[k - 1] - start), words, &clean);
        Seg s;
        s.rawLen = (unsigned int)clean.size();
        s.crc = coopstore::Crc32(clean.data(), clean.size());
        CompressSegment((const unsigned char*)clean.data(), clean.size(), &s.bytes);
        if (used + s.bytes.size() > cap) break;
        used += s.bytes.size();
        ipsAll += (unsigned int)ips;
        newest.push_back(s);
        --k;
    }
    pack->ipsScrubbed += ipsAll;
    if (k > 0) pack->rawDropped += ends[k - 1];
    pack->segs.insert(pack->segs.end(), newest.rbegin(), newest.rend());
    return true;
}
inline unsigned long long PackBytes(const LogPack& p, size_t firstKept)
{
    unsigned long long n = 0;
    for (size_t k = firstKept; k < p.segs.size(); ++k) n += p.segs[k].bytes.size();
    return n;
}
/* Drops the oldest segments until the kept ones (plus kFinalBlock) are at most `cap` bytes. */
inline void CapPack(LogPack* p, unsigned long long cap)
{
    size_t first = 0;
    while (first < p->segs.size() && PackBytes(*p, first) + sizeof(kFinalBlock) > cap)
    {
        p->rawDropped += p->segs[first].rawLen;
        ++first;
    }
    if (first > 0) p->segs.erase(p->segs.begin(), p->segs.begin() + (long)first);
}
/* The kept segments [first, end) as one DEFLATE stream, with its raw length and CRC. */
inline void JoinPackRange(const LogPack& p, size_t first, size_t end, std::vector<unsigned char>* stream, unsigned long long* rawLen,
                          unsigned int* crc)
{
    stream->clear();
    *rawLen = 0;
    *crc = 0;
    if (end > p.segs.size()) end = p.segs.size();
    for (size_t k = first; k < end; ++k)
    {
        stream->insert(stream->end(), p.segs[k].bytes.begin(), p.segs[k].bytes.end());
        *crc = Crc32Combine(*crc, p.segs[k].crc, p.segs[k].rawLen);
        *rawLen += p.segs[k].rawLen;
    }
    stream->push_back(kFinalBlock[0]);
    stream->push_back(kFinalBlock[1]);
}
/* The kept segments from `first` on as one DEFLATE stream, with its raw length and CRC. */
inline void JoinPack(const LogPack& p, size_t first, std::vector<unsigned char>* stream, unsigned long long* rawLen, unsigned int* crc)
{
    JoinPackRange(p, first, p.segs.size(), stream, rawLen, crc);
}

/* ---------------------------------------------------------------------------------------------------------------------
   THE SIZE BUDGET (372). Each part of the zip is `fixed` bytes that are never cut (its headers, its final block, a whole
   crash file) plus its segments' bytes. Orders, cut first to last: kOrderOlderLog, kOrderPrevLog, kOrderArea, kOrderNearby,
   kOrderServerLog, kOrderThisLog, kOrderCrash; kOrderKeep is never cut. kOrderServerLog is the log of the world server this
   computer runs, so a report from the host also shows the server's side. The two earlier launches' logs take kOrderOlderLog and kOrderPrevLog
   by EarlierLogOrder. A part may carry a `floor`: segment bytes it keeps through pass 1 (SetBudgetFloors shares the room
   among the logs, so one big log cannot push every other log out of the report).
   Pass 1: while the total is over the limit, the oldest kept segment (the newest, for a `cutFromEnd` part: a launch's opening
   part keeps its first bytes) of the lowest-`order` part that may still lose one is dropped (among parts of equal order, the one with the higher cutFirst, then the one with the most kept bytes). A part with a floor may lose a segment only while
   its kept bytes are ABOVE its floor, so it can end up to one segment under it; this way, when the fixed bytes plus the
   floors are within the limit, pass 1 alone always fits. A part with floor 0 may lose every segment in pass 1.
   Pass 2 (still over the limit): the same order with the floors ignored. Then, when no part has a segment left to drop, a
   `droppable` part goes whole, lowest order first. With every floor 0 the result is the same as with no floors at all.
   The result says, per part, how many leading segments go and whether the part goes whole; PartLeftOut says whether
   nothing of a part is left.
   ------------------------------------------------------------------------------------------------------------------ */
/* kOrderKeptCrash: a file of a launch that did not quit normally, kept in the mod's crashes folder (src/common/crashkeep.h) -
   below every other order, so it is cut before any other part loses a byte, and SetBudgetFloors gives it no floor. */
/* kOrderArea (T-1402, owner 1740 a): the stored copy of the reporter's map square (src/common/areareport.h) - each file whole or not
   at all, cut after the two earlier launches' logs and before the nearby players' logs, the world server's log and this launch's log. */
enum { kOrderKeptCrash = -1, kOrderOlderLog = 0, kOrderPrevLog = 1, kOrderArea = 2, kOrderNearby = 3, kOrderServerLog = 4, kOrderThisLog = 5, kOrderCrash = 6, kOrderKeep = 9 };
/* The budget order of kept earlier launch `launch`'s log (1 = the previous launch, 2 = the one before it), given which of them
   the attached crash file ended (`crashLaunch` 1, 2, or 0 = none): the crashed launch's log is cut after the other one; with no
   crash, or a crash that ended launch 1, the log from two launches ago is cut first. */
inline int EarlierLogOrder(int launch, int crashLaunch)
{
    const int keptLonger = crashLaunch == 2 ? 2 : 1;
    return launch == keptLonger ? (int)kOrderPrevLog : (int)kOrderOlderLog;
}
struct BudgetPart
{
    unsigned long long fixed;
    std::vector<unsigned long long> segBytes;
    int order;
    bool droppable;
    unsigned long long floor;   /* segment bytes kept through pass 1 (0 = none) */
    int cutFirst;               /* among parts of one order, a higher cutFirst loses its segments first (the parts of one
                                   launch's log: its middle .prev 2, its opening .start 1, its newest part 0) */
    bool cutFromEnd;            /* its segments go from the end, so its first bytes stay (a launch's opening part) */
    BudgetPart() : fixed(0), order(kOrderKeep), droppable(false), floor(0), cutFirst(0), cutFromEnd(false) {}
};
struct BudgetCut
{
    std::vector<size_t> dropSegs;   /* per part: segments dropped - the leading ones, or the trailing ones of a cutFromEnd part */
    std::vector<int> dropped;       /* per part: 1 = left out whole */
    unsigned long long total;       /* the total after the cuts */
    bool fits;
};
/* 1 when nothing of part `k` goes into the report: it was left out whole, or it is a log with segments and lost every one. */
inline bool PartLeftOut(const std::vector<BudgetPart>& parts, const BudgetCut& c, size_t k)
{
    return c.dropped[k] != 0 || (!parts[k].segBytes.empty() && c.dropSegs[k] >= parts[k].segBytes.size());
}
/* The logs' floors. The room is the limit less every part's fixed bytes; it is shared 35% this launch's log (kOrderThisLog),
   10% the log of the world server this computer runs (kOrderServerLog), 20% the earlier log kept longer (kOrderPrevLog), 10%
   the other earlier log (kOrderOlderLog) and 25% the nearby players' logs (kOrderNearby); the parts of one order split its
   share equally - except a launch's opening and middle parts (cutFirst above 0): when its order has a part with cutFirst 0,
   only those split the share, so a launch's newest part keeps the whole share its log had before the log was cut into
   parts. The crash file and the never-cut parts get no floor.
   A log whose segments come to less than its share gets its whole size as its floor. The room no log takes (a smaller log's
   rest, a share with no log, rounding) goes to the logs that have more, this launch's log first, then kOrderServerLog,
   kOrderPrevLog, kOrderNearby, kOrderOlderLog (parts of one order in list order), each up to its whole size. With no world
   server log its share is room no log takes, so this launch's log then gets what it got before that log had a share. The floors never add up to
   more than the room; with no room every floor is 0.
   T-1402: the area files (kOrderArea) are taken first: up to kAreaShare percent of the room, each file whole, in list order (the
   reporter's own stored square first), a file that does not fit in what is left gets floor 0; the logs share the room less what the
   area files took. With no area file the logs' floors are exactly what they were before. */
const unsigned int kAreaShare = 15u;   /* T-1402: percent of the room the area files may keep through pass 1 */
inline void SetBudgetFloors(std::vector<BudgetPart>* parts, unsigned long long limit)
{
    std::vector<BudgetPart>& p = *parts;
    unsigned long long fixed = 0;
    for (size_t i = 0; i < p.size(); ++i) { fixed += p[i].fixed; p[i].floor = 0; }
    unsigned long long room = fixed < limit ? limit - fixed : 0;
    {   /* T-1402: the area files' floors, each file whole or 0 */
        unsigned long long areaLeft = room * kAreaShare / 100u, areaGiven = 0;
        for (size_t i = 0; i < p.size(); ++i)
        {
            if (p[i].order != kOrderArea) continue;
            unsigned long long w = 0;
            for (size_t k = 0; k < p[i].segBytes.size(); ++k) w += p[i].segBytes[k];
            if (w == 0 || w > areaLeft) continue;
            p[i].floor = w;
            areaLeft -= w;
            areaGiven += w;
        }
        room -= areaGiven;
    }
    static const int kFloorKinds = 5;
    static const int kFloorOrders[kFloorKinds] = { kOrderThisLog, kOrderServerLog, kOrderPrevLog, kOrderNearby, kOrderOlderLog };
    static const unsigned int kFloorShare[kFloorKinds] = { 35u, 10u, 20u, 25u, 10u };   /* percent of the room; they add up to 100 */
    std::vector<unsigned long long> whole(p.size(), 0);
    unsigned long long given = 0;
    for (int o = 0; o < kFloorKinds; ++o)
    {
        size_t n = 0, newest = 0;
        for (size_t i = 0; i < p.size(); ++i) if (p[i].order == kFloorOrders[o]) { ++n; if (p[i].cutFirst == 0) ++newest; }
        if (n == 0) continue;
        const bool newestOnly = newest > 0;
        const unsigned long long share = room * kFloorShare[o] / 100u / (newestOnly ? newest : n);
        for (size_t i = 0; i < p.size(); ++i)
        {
            if (p[i].order != kFloorOrders[o]) continue;
            for (size_t k = 0; k < p[i].segBytes.size(); ++k) whole[i] += p[i].segBytes[k];
            if (newestOnly && p[i].cutFirst != 0) continue;   /* an opening or middle part: no share (spare room below) */
            p[i].floor = whole[i] < share ? whole[i] : share;
            given += p[i].floor;
        }
    }
    unsigned long long spare = room - given;
    for (int o = 0; o < kFloorKinds && spare != 0; ++o)
    {
        for (size_t i = 0; i < p.size() && spare != 0; ++i)
        {
            if (p[i].order != kFloorOrders[o] || p[i].floor >= whole[i]) continue;
            const unsigned long long more = whole[i] - p[i].floor < spare ? whole[i] - p[i].floor : spare;
            p[i].floor += more;
            spare -= more;
        }
    }
}
inline BudgetCut PlanBudget(const std::vector<BudgetPart>& parts, unsigned long long limit)
{
    BudgetCut c;
    c.dropSegs.assign(parts.size(), 0);
    c.dropped.assign(parts.size(), 0);
    std::vector<unsigned long long> kept(parts.size(), 0);
    c.total = 0;
    for (size_t i = 0; i < parts.size(); ++i)
    {
        for (size_t k = 0; k < parts[i].segBytes.size(); ++k) kept[i] += parts[i].segBytes[k];
        c.total += parts[i].fixed + kept[i];
    }
    for (int pass = 1; pass <= 2; ++pass)
    {
        while (c.total > limit)
        {
            int best = -1;
            for (size_t i = 0; i < parts.size(); ++i)
            {
                if (c.dropped[i] != 0 || parts[i].order == kOrderKeep || c.dropSegs[i] >= parts[i].segBytes.size()) continue;
                if (pass == 1 && parts[i].floor != 0 && kept[i] <= parts[i].floor) continue;   /* at or under its floor */
                if (best < 0 || parts[i].order < parts[(size_t)best].order
                    || (parts[i].order == parts[(size_t)best].order && parts[i].cutFirst > parts[(size_t)best].cutFirst)
                    || (parts[i].order == parts[(size_t)best].order && parts[i].cutFirst == parts[(size_t)best].cutFirst
                        && kept[i] > kept[(size_t)best])) best = (int)i;
            }
            if (best < 0) break;
            const size_t b = (size_t)best;
            const size_t seg = parts[b].cutFromEnd ? parts[b].segBytes.size() - 1 - c.dropSegs[b] : c.dropSegs[b];
            const unsigned long long s = parts[b].segBytes[seg];
            ++c.dropSegs[b];
            kept[b] -= s;
            c.total -= s;
        }
    }
    /* no segment left to drop: droppable parts go whole */
    while (c.total > limit)
    {
        int best = -1;
        for (size_t i = 0; i < parts.size(); ++i)
        {
            if (c.dropped[i] != 0 || !parts[i].droppable) continue;
            if (best < 0 || parts[i].order < parts[(size_t)best].order) best = (int)i;
        }
        if (best < 0) break;
        c.dropped[(size_t)best] = 1;
        c.total -= parts[(size_t)best].fixed + kept[(size_t)best];
        kept[(size_t)best] = 0;
    }
    c.fits = c.total <= limit;
    return c;
}

/* ---------------------------------------------------------------------------------------------------------------------
   THE ZIP (PKWARE APPNOTE 4.3: local headers, central directory, end record; no zip64 - it stays under 8 MB). Names are
   UTF-8 (flag bit 11). method 0 = stored, 8 = deflate.
   ------------------------------------------------------------------------------------------------------------------ */
struct ZipEntry
{
    std::string name;
    unsigned short method;
    unsigned int crc;
    unsigned int rawLen;
    std::vector<unsigned char> data;   /* as stored in the zip */
    ZipEntry() : method(0), crc(0), rawLen(0) {}
};
inline ZipEntry StoredEntry(const std::string& name, const std::string& text)
{
    ZipEntry e;
    e.name = name;
    e.method = 0;
    e.rawLen = (unsigned int)text.size();
    e.crc = coopstore::Crc32(text.data(), text.size());
    e.data.assign(text.begin(), text.end());
    return e;
}
/* The bytes a zip spends on one entry besides its data. */
inline unsigned long long ZipEntryOverhead(const std::string& name) { return 30u + 46u + 2u * (unsigned long long)name.size(); }
const unsigned int kZipEndBytes = 22;
inline void Put16(std::vector<unsigned char>* b, unsigned int v) { b->push_back((unsigned char)(v & 0xFFu)); b->push_back((unsigned char)((v >> 8) & 0xFFu)); }
inline void Put32(std::vector<unsigned char>* b, unsigned int v) { Put16(b, v & 0xFFFFu); Put16(b, (v >> 16) & 0xFFFFu); }
/* MS-DOS date and time words for a calendar time (years before 1980 read as 1980). */
inline unsigned int DosTime(int hour, int minute, int second) { return ((unsigned int)hour << 11) | ((unsigned int)minute << 5) | ((unsigned int)second / 2u); }
inline unsigned int DosDate(int year, int month, int day) { if (year < 1980) year = 1980; return ((unsigned int)(year - 1980) << 9) | ((unsigned int)month << 5) | (unsigned int)day; }
/* A zip record signature: the letters P K followed by the record kind (3 4 local file, 1 2 central entry, 5 6 end), stored
   little-endian as the zip format writes it. */
inline unsigned int ZipSig(unsigned int a, unsigned int b) { return 0x50u | (0x4Bu << 8) | (a << 16) | (b << 24); }
inline std::vector<unsigned char> BuildZip(const std::vector<ZipEntry>& es, unsigned int dosTime, unsigned int dosDate)
{
    std::vector<unsigned char> z;
    std::vector<unsigned int> offsets;
    for (size_t i = 0; i < es.size(); ++i)
    {
        const ZipEntry& e = es[i];
        offsets.push_back((unsigned int)z.size());
        Put32(&z, ZipSig(3, 4)); Put16(&z, 20); Put16(&z, 0x0800u); Put16(&z, e.method);
        Put16(&z, dosTime); Put16(&z, dosDate); Put32(&z, e.crc); Put32(&z, (unsigned int)e.data.size()); Put32(&z, e.rawLen);
        Put16(&z, (unsigned int)e.name.size()); Put16(&z, 0);
        z.insert(z.end(), e.name.begin(), e.name.end());
        z.insert(z.end(), e.data.begin(), e.data.end());
    }
    const unsigned int cdStart = (unsigned int)z.size();
    for (size_t i = 0; i < es.size(); ++i)
    {
        const ZipEntry& e = es[i];
        Put32(&z, ZipSig(1, 2)); Put16(&z, 20); Put16(&z, 20); Put16(&z, 0x0800u); Put16(&z, e.method);
        Put16(&z, dosTime); Put16(&z, dosDate); Put32(&z, e.crc); Put32(&z, (unsigned int)e.data.size()); Put32(&z, e.rawLen);
        Put16(&z, (unsigned int)e.name.size()); Put16(&z, 0); Put16(&z, 0); Put16(&z, 0); Put16(&z, 0); Put32(&z, 0);
        Put32(&z, offsets[i]);
        z.insert(z.end(), e.name.begin(), e.name.end());
    }
    const unsigned int cdSize = (unsigned int)z.size() - cdStart;
    Put32(&z, ZipSig(5, 6)); Put16(&z, 0); Put16(&z, 0); Put16(&z, (unsigned int)es.size()); Put16(&z, (unsigned int)es.size());
    Put32(&z, cdSize); Put32(&z, cdStart); Put16(&z, 0);
    return z;
}

/* ---------------------------------------------------------------------------------------------------------------------
   THE UPLOAD: multipart/form-data with three fields - `description` (the player's text), `info` (one line: game build and
   where the report was made) and `report` (the zip, filename bug-report.zip). The boundary is `seed` grown until it occurs in
   no field.
   ------------------------------------------------------------------------------------------------------------------ */
inline bool Contains(const std::vector<unsigned char>& hay, const std::string& needle)
{
    if (needle.empty() || hay.size() < needle.size()) return false;
    for (size_t i = 0; i + needle.size() <= hay.size(); ++i)
        if (hay[i] == (unsigned char)needle[0] && std::memcmp(&hay[i], needle.data(), needle.size()) == 0) return true;
    return false;
}
inline std::string PickBoundary(const std::string& seed, const std::string& desc, const std::string& info, const std::vector<unsigned char>& zip)
{
    std::string b = seed;
    for (int k = 0; k < 64; ++k)
    {
        if (desc.find(b) == std::string::npos && info.find(b) == std::string::npos && !Contains(zip, b)) return b;
        b += (char)('a' + (k % 26));
    }
    return b;
}
/* T-1401 step 2c: `extra` = more text fields after `info`, as name / value pairs (a friend's upload: thread_id, and on the test
   service only test_status). Names and values are the game's own (digits and words), never the player's text. */
typedef std::vector<std::pair<std::string, std::string> > FormFields;
inline std::vector<unsigned char> BuildMultipartWith(const std::string& boundary, const std::string& desc, const std::string& info,
                                                     const FormFields& extra, const std::vector<unsigned char>& zip)
{
    std::string head;
    head += "--" + boundary + "\r\nContent-Disposition: form-data; name=\"description\"\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n";
    head += desc;
    head += "\r\n--" + boundary + "\r\nContent-Disposition: form-data; name=\"info\"\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n";
    head += info;
    for (size_t k = 0; k < extra.size(); ++k)
    {
        head += "\r\n--" + boundary + "\r\nContent-Disposition: form-data; name=\"" + extra[k].first + "\"\r\nContent-Type: text/plain; charset=utf-8\r\n\r\n";
        head += extra[k].second;
    }
    head += "\r\n--" + boundary + "\r\nContent-Disposition: form-data; name=\"report\"; filename=\"bug-report.zip\"\r\nContent-Type: application/zip\r\n\r\n";
    const std::string tail = "\r\n--" + boundary + "--\r\n";
    std::vector<unsigned char> body(head.begin(), head.end());
    body.insert(body.end(), zip.begin(), zip.end());
    body.insert(body.end(), tail.begin(), tail.end());
    return body;
}
inline std::vector<unsigned char> BuildMultipart(const std::string& boundary, const std::string& desc, const std::string& info,
                                                 const std::vector<unsigned char>& zip)
{ return BuildMultipartWith(boundary, desc, info, FormFields(), zip); }

/* ---------------------------------------------------------------------------------------------------------------------
   KENSHI'S CRASH FILE (367 a, 581). The mod keeps the logs of the two launches before this one (copy 1 = launch 1, the
   previous launch; copy 2 = launch 2, the one before it). A crashDump*_x64.zip or .dmp in the game folder ended kept launch n
   when it was written within kCrashNearSec of copy n's last line and no later than the next launch began. For launch 1 that
   bound is this launch's start. For launch 2 it is copy 1's last line (this launch's start when copy 1 is absent): the
   tightest launch-1 time the mod can read, as its log lines carry no clock time and Windows can give a log re-created under
   the same name the creation time of the file that had the name before. When both launches fit (launch 1 was shorter than
   the window), the launch whose last line is closer to the crash file wins; a tie goes to launch 1.
   Of the crash files that ended a kept launch, one is attached: launch 1's before launch 2's, then a .zip before a .dmp, the
   newest first. Times are seconds on one clock; a log end of 0 = that copy is absent (no crash is placed in it).
   ------------------------------------------------------------------------------------------------------------------ */
inline long long CrashDistance(long long crashAt, long long logEnd) { return crashAt >= logEnd ? crashAt - logEnd : logEnd - crashAt; }
inline bool CrashNear(long long crashAt, long long logEnd)
{
    return logEnd > 0 && CrashDistance(crashAt, logEnd) <= (long long)kCrashNearSec;
}
/* Which kept earlier launch a crash file written at `crashAt` ended: 1, 2, or 0 = neither. */
inline int CrashLaunch(long long crashAt, long long thisLaunchStart, long long log1End, long long log2End)
{
    if (crashAt <= 0 || crashAt > thisLaunchStart) return 0;
    const long long launch1Bound = log1End > 0 ? log1End : thisLaunchStart;
    const bool in1 = CrashNear(crashAt, log1End);
    const bool in2 = crashAt <= launch1Bound && CrashNear(crashAt, log2End);
    if (in1 && in2) return CrashDistance(crashAt, log2End) < CrashDistance(crashAt, log1End) ? 2 : 1;
    return in1 ? 1 : (in2 ? 2 : 0);
}
/* Launch 1's test alone: did a crash file written at `crashAt` end the previous launch? */
inline bool CrashFromLastLaunch(long long crashAt, long long prevLogEnd, long long thisLaunchStart)
{
    return CrashLaunch(crashAt, thisLaunchStart, prevLogEnd, 0) == 1;
}
/* "crashDump1.0.68_x64.zip" -> 2, "...dmp" -> 1, anything else 0 (a zip is preferred over a dump of the same crash). */
inline int CrashFileKind(const std::string& name)
{
    std::string l;
    for (size_t i = 0; i < name.size(); ++i) l += (char)((name[i] >= 'A' && name[i] <= 'Z') ? name[i] + 32 : name[i]);
    if (l.compare(0, 9, "crashdump") != 0) return 0;
    if (l.size() > 8 && l.compare(l.size() - 8, 8, "_x64.zip") == 0) return 2;
    if (l.size() > 8 && l.compare(l.size() - 8, 8, "_x64.dmp") == 0) return 1;
    return 0;
}

/* ---------------------------------------------------------------------------------------------------------------------
   NEARBY PLAYERS' LOGS (366, 377). The reporting game sends LOG_ASK by LIVE route AREA for its player's sector - the world
   server delivers it to every other game that has that sector in its delivery area (loaded + one ring), i.e. the nearby
   players. Each answers, without telling its player, with its CURRENT log (scrubbed, compressed, capped to kNearbyLogMax) as
   a bundle in LOG_PARTs by LIVE route SLOT back to the asker. Both are game-to-game messages the world server only relays;
   the receiving game reads them in its store layer (liverelay.h LiveInnerRoadLocal), never in the arrival queue.
     LOG_ASK   (cooplive::kInnerLogAsk)   {u32 ask id, u32 most bytes wanted, i32 sector x, i32 sector y,
                                          16-byte report label}                                                32 bytes
     LOG_REPLY (cooplive::kInnerLogReply) {u32 ask id, u32 code, u32 detail}                                   12 bytes
     LOG_PART  (cooplive::kInnerLogPart)  {u32 ask id, u32 part, u32 parts, u32 bundle length, part bytes}     16 + up to kLogPartMax
   T-1401 step 2b (owner 1741 b, design D1, F1168; game-to-game protocol 232): every asked game answers AT ONCE with one
   LOG_REPLY (route SLOT back to the asker), decided from its own state when the ask arrives and sent before any packing:
     1 sending        detail = its current log's size in bytes before packing (the parts follow)
     2 busy, queued   detail = its place in its queue of waiting asks (1..kAnswerQueueMax); 0 = the queue is full, not answered.
                      When its turn comes (within kNearbyTotalMs of the ask) it replies again - 1 sending, or another code.
     3 answered you   detail = seconds since it last answered this asker (one answer per asker per kAnswerSlotGapMs)
     4 log unreadable detail 0
     5 not loaded     detail 0 - the asked sector is only in its delivery ring, not loaded there; nothing is sent (1741 b)
   The sector lets the asked game tell 5 from the others; the report label is for step 2c (the asked game's own upload, 1742 a).
   The 8-byte LOG_ASK of protocols before 232 is no longer sent or read.
     bundle  {u32 'KMLB', u32 1, u32 name length, name, u64 raw total, u64 raw dropped, u32 IPs scrubbed, u32 segments,
              segments x {u32 raw length, u32 CRC, u32 compressed length}, the segments' bytes in order}
   ------------------------------------------------------------------------------------------------------------------ */
const unsigned int kBundleMagic = 0x424C4D4Bu;   /* "KMLB" */
const size_t kLogLabelBytes = 16, kLogAskBytes = 16 + kLogLabelBytes, kLogReplyBytes = 12, kLogPartHeader = 16;
const int kAskSectorGrid = 64;   /* = cooplive::kAreaGrid (liverelay.h; the offline suite checks) */
inline void PutLe32(std::vector<char>* b, unsigned int v) { char t[4]; std::memcpy(t, &v, 4); b->insert(b->end(), t, t + 4); }
inline unsigned int GetLe32(const char* p) { unsigned int v = 0; std::memcpy(&v, p, 4); return v; }
struct LogAsk
{
    unsigned int askId, maxBytes;
    int sx, sy;                          /* the asker's player sector - the part of the map the report is about */
    unsigned char label[kLogLabelBytes]; /* the report's label (step 2c: the asked game's own upload carries it) */
    LogAsk() : askId(0), maxBytes(0), sx(-1), sy(-1) { std::memset(label, 0, sizeof(label)); }
};
inline void LogAskEncode(std::vector<char>* b, const LogAsk& a)
{
    b->clear(); PutLe32(b, a.askId); PutLe32(b, a.maxBytes); PutLe32(b, (unsigned int)a.sx); PutLe32(b, (unsigned int)a.sy);
    b->insert(b->end(), (const char*)a.label, (const char*)a.label + kLogLabelBytes);
}
/* false for any other length, ask id 0, or a sector off the 64 x 64 grid */
inline bool LogAskDecode(const char* p, size_t n, LogAsk* out)
{
    if (p == 0 || out == 0 || n != kLogAskBytes) return false;
    LogAsk a;
    a.askId = GetLe32(p); a.maxBytes = GetLe32(p + 4); a.sx = (int)GetLe32(p + 8); a.sy = (int)GetLe32(p + 12);
    std::memcpy(a.label, p + 16, kLogLabelBytes);
    if (a.askId == 0 || a.sx < 0 || a.sx >= kAskSectorGrid || a.sy < 0 || a.sy >= kAskSectorGrid) return false;
    *out = a;
    return true;
}
/* The label as 32 lower-case hex characters (log lines). */
inline std::string LabelHex(const unsigned char* l)
{
    static const char* const h = "0123456789abcdef";
    std::string o;
    for (size_t i = 0; i < kLogLabelBytes; ++i) { o += h[l[i] >> 4]; o += h[l[i] & 15]; }
    return o;
}
enum { kReplySending = 1, kReplyQueued = 2, kReplyAnsweredYou = 3, kReplyLogUnreadable = 4, kReplyNotLoaded = 5 };
inline void LogReplyEncode(std::vector<char>* b, unsigned int askId, unsigned int code, unsigned int detail)
{ b->clear(); PutLe32(b, askId); PutLe32(b, code); PutLe32(b, detail); }
/* false for any other length, ask id 0, a code outside 1..5, a queue place past kAnswerQueueMax, an 'answered you' older than the
   one-minute rule allows, or a detail on codes 4 / 5 */
inline bool LogReplyDecode(const char* p, size_t n, unsigned int* askId, unsigned int* code, unsigned int* detail)
{
    if (p == 0 || n != kLogReplyBytes) return false;
    const unsigned int id = GetLe32(p), c = GetLe32(p + 4), d = GetLe32(p + 8);
    if (id == 0 || c < (unsigned int)kReplySending || c > (unsigned int)kReplyNotLoaded) return false;
    if (c == (unsigned int)kReplyQueued && d > kAnswerQueueMax) return false;
    if (c == (unsigned int)kReplyAnsweredYou && d > kAnswerSlotGapMs / 1000u) return false;
    if ((c == (unsigned int)kReplyLogUnreadable || c == (unsigned int)kReplyNotLoaded) && d != 0) return false;
    *askId = id; *code = c; *detail = d;
    return true;
}
/* THE ASKED GAME'S QUEUE: asks that came while it was busy, oldest first, at most kAnswerQueueMax. A slot already waiting is not
   added twice - its entry takes the newer ask and keeps its place. Add gives the place (1..max), 0 when full. */
struct AskWaiting { LogAsk ask; unsigned int slot; unsigned int arrivedMs; };
struct AskQueue
{
    std::vector<AskWaiting> q;
    unsigned int Add(const AskWaiting& w)
    {
        for (size_t i = 0; i < q.size(); ++i)
            if (q[i].slot == w.slot) { q[i] = w; return (unsigned int)i + 1u; }
        if (q.size() >= kAnswerQueueMax) return 0;
        q.push_back(w);
        return (unsigned int)q.size();
    }
    /* every waiting ask of `slot` (a player who left); how many */
    size_t DropSlot(unsigned int slot)
    {
        size_t n = 0;
        for (size_t i = q.size(); i-- > 0;) if (q[i].slot == slot) { q.erase(q.begin() + (long)i); ++n; }
        return n;
    }
    bool Take(AskWaiting* out)
    {
        if (q.empty() || out == 0) return false;
        *out = q[0];
        q.erase(q.begin());
        return true;
    }
    size_t Size() const { return q.size(); }
};
/* How many parts a bundle of `total` bytes travels in (at least one). */
inline unsigned int PartCountFor(unsigned int total) { return total == 0 ? 1u : (total + kLogPartMax - 1u) / kLogPartMax; }

/* ---------------------------------------------------------------------------------------------------------------------
   T-1401 STEP 2c (owner 1784, F1277 design a; game-to-game protocol 236): THE REPORT'S THREAD. Once the reporting game's upload
   is answered 'sent thread=<id>', it sends LOG_THREAD (route SLOT) to every game that answered its LOG_ASK - except a game that
   only replied 'not loaded here' (5), which sends nothing (1741 b) - and each of those games uploads its own current and previous
   logs into that thread, with thread_id. A friend's game shows NOTHING on screen for any of this, success or failure: its log only.
     LOG_THREAD (cooplive::kInnerLogThread) {u32 ask id, 16-byte report label, u64 thread id}                    28 bytes
   ------------------------------------------------------------------------------------------------------------------ */
const size_t kLogThreadBytes = 4 + kLogLabelBytes + 8;
struct LogThread
{
    unsigned int askId;
    unsigned char label[kLogLabelBytes];
    unsigned long long thread;
    LogThread() : askId(0), thread(0) { std::memset(label, 0, sizeof(label)); }
};
inline void LogThreadEncode(std::vector<char>* b, const LogThread& t)
{
    b->clear(); PutLe32(b, t.askId);
    b->insert(b->end(), (const char*)t.label, (const char*)t.label + kLogLabelBytes);
    PutLe32(b, (unsigned int)(t.thread & 0xFFFFFFFFull)); PutLe32(b, (unsigned int)(t.thread >> 32));
}
/* false for any other length, ask id 0 or thread 0 */
inline bool LogThreadDecode(const char* p, size_t n, LogThread* out)
{
    if (p == 0 || out == 0 || n != kLogThreadBytes) return false;
    LogThread t;
    t.askId = GetLe32(p);
    std::memcpy(t.label, p + 4, kLogLabelBytes);
    t.thread = (unsigned long long)GetLe32(p + 4 + kLogLabelBytes) | ((unsigned long long)GetLe32(p + 8 + kLogLabelBytes) << 32);
    if (t.askId == 0 || t.thread == 0) return false;
    *out = t;
    return true;
}
/* Which games the reporter tells: every game it heard from, except one whose only word was 'not loaded here' (5) - parts that
   started arriving count as an answer whatever the reply said. */
inline bool ThreadGoesTo(unsigned int lastCode, bool partsStarted)
{
    return partsStarted || (lastCode != 0 && lastCode != (unsigned int)kReplyNotLoaded);
}
/* THE FRIEND'S ACCEPT RULE: a LOG_THREAD is taken only for a report this game was asked about (the same asking slot, ask id and
   label, noted when the ask arrived and was not answered 'not loaded here') within kThreadAcceptMs, and once per ask. The list
   keeps the newest kAskedAboutMax asks. */
const unsigned int kThreadAcceptMs = 5u * 60u * 1000u, kAskedAboutMax = 16;
/* THE REPORTER'S SIDE OF THAT WINDOW (F1287 review): a report whose upload is answered with a thread only after a TRY AGAIN can be
   answered long after its ask. The reporter decides from the fact it holds - how long ago it asked (`askAgeMs`, its own clock) -
   and sends no LOG_THREAD past kThreadAcceptMs: every nearby game would refuse it (the ask came more than 5 minutes ago), so the
   reporter's log says why and nothing is sent. A TRY AGAIN does not ask the nearby games again (it posts the report packed before). */
inline bool ThreadAskStillFresh(unsigned int askAgeMs) { return askAgeMs <= kThreadAcceptMs; }
enum { kThrAccept = 0, kThrNotAsked = 1, kThrTooOld = 2, kThrAlreadyUploaded = 3 };
inline const char* ThreadRefusalWords(int r)
{
    if (r == kThrNotAsked) return "this game was not asked about that report by that player (no matching ask, ask id and label)";
    if (r == kThrTooOld) return "the ask came more than 5 minutes ago";
    if (r == kThrAlreadyUploaded) return "this game already uploaded its logs for that report";
    return "accepted";
}
struct AskedAbout { unsigned int slot, askId, atMs; unsigned char label[kLogLabelBytes]; int used; };
struct AskedList
{
    std::vector<AskedAbout> v;   /* oldest first */
    void Note(unsigned int slot, unsigned int askId, const unsigned char* label, unsigned int nowMs)
    {
        for (size_t i = 0; i < v.size(); ++i)
            if (v[i].slot == slot && v[i].askId == askId && std::memcmp(v[i].label, label, kLogLabelBytes) == 0) return;   /* a queued ask's second look */
        AskedAbout a;
        a.slot = slot; a.askId = askId; a.atMs = nowMs; a.used = 0;
        std::memcpy(a.label, label, kLogLabelBytes);
        if (v.size() >= kAskedAboutMax) v.erase(v.begin());
        v.push_back(a);
    }
    int Accept(const LogThread& t, unsigned int fromSlot, unsigned int nowMs)
    {
        for (size_t i = 0; i < v.size(); ++i)
        {
            if (v[i].slot != fromSlot || v[i].askId != t.askId || std::memcmp(v[i].label, t.label, kLogLabelBytes) != 0) continue;
            if (v[i].used) return kThrAlreadyUploaded;
            if (nowMs - v[i].atMs > kThreadAcceptMs) return kThrTooOld;
            v[i].used = 1;
            return kThrAccept;
        }
        return kThrNotAsked;
    }
};
/* The thread id as decimal text (form field, log lines). */
inline std::string ThreadText(unsigned long long t) { char b[32]; std::sprintf(b, "%llu", t); return b; }
/* Part `k` of `bundle`. */
inline void LogPartEncode(std::vector<char>* b, unsigned int askId, const std::vector<char>& bundle, unsigned int k)
{
    b->clear();
    const unsigned int total = (unsigned int)bundle.size();
    const unsigned int parts = PartCountFor(total);
    PutLe32(b, askId); PutLe32(b, k); PutLe32(b, parts); PutLe32(b, total);
    const size_t at = (size_t)k * kLogPartMax;
    if (at < bundle.size())
    {
        const size_t len = (bundle.size() - at) < kLogPartMax ? (bundle.size() - at) : kLogPartMax;
        b->insert(b->end(), bundle.begin() + (long)at, bundle.begin() + (long)(at + len));
    }
}
struct LogPart { unsigned int askId, part, parts, total; const char* data; size_t len; };
inline bool LogPartDecode(const char* p, size_t n, LogPart* out)
{
    if (p == 0 || n < kLogPartHeader) return false;
    out->askId = GetLe32(p); out->part = GetLe32(p + 4); out->parts = GetLe32(p + 8); out->total = GetLe32(p + 12);
    out->data = p + kLogPartHeader; out->len = n - kLogPartHeader;
    if (out->askId == 0 || out->total > kNearbyLogMax + 4096u) return false;
    if (out->parts != PartCountFor(out->total) || out->part >= out->parts) return false;
    const size_t at = (size_t)out->part * kLogPartMax;
    const size_t want = out->total == 0 ? 0 : (((size_t)out->total - at) < kLogPartMax ? ((size_t)out->total - at) : (size_t)kLogPartMax);
    return out->len == want;
}
/* One answering game's parts, put together. Add returns false for a part that disagrees with the first one's shape. */
struct PartsJoin
{
    unsigned int parts, total, have;
    std::vector<char> data;
    std::vector<char> got;
    PartsJoin() : parts(0), total(0), have(0) {}
    bool Add(const LogPart& p)
    {
        if (parts == 0) { parts = p.parts; total = p.total; data.assign(p.total, 0); got.assign(p.parts, 0); }
        if (p.parts != parts || p.total != total) return false;
        if (got[p.part] != 0) return true;   /* a repeat changes nothing */
        if (p.len != 0) std::memcpy(&data[(size_t)p.part * kLogPartMax], p.data, p.len);
        got[p.part] = 1;
        ++have;
        return true;
    }
    bool Complete() const { return parts != 0 && have == parts; }
};
inline std::vector<char> BundleEncode(const std::string& name, const LogPack& p)
{
    std::vector<char> b;
    const std::string nm = name.size() > kNameMaxBytes ? name.substr(0, kNameMaxBytes) : name;
    PutLe32(&b, kBundleMagic); PutLe32(&b, 1); PutLe32(&b, (unsigned int)nm.size());
    b.insert(b.end(), nm.begin(), nm.end());
    PutLe32(&b, (unsigned int)(p.rawTotal & 0xFFFFFFFFu)); PutLe32(&b, (unsigned int)(p.rawTotal >> 32));
    PutLe32(&b, (unsigned int)(p.rawDropped & 0xFFFFFFFFu)); PutLe32(&b, (unsigned int)(p.rawDropped >> 32));
    PutLe32(&b, p.ipsScrubbed); PutLe32(&b, (unsigned int)p.segs.size());
    for (size_t k = 0; k < p.segs.size(); ++k) { PutLe32(&b, p.segs[k].rawLen); PutLe32(&b, p.segs[k].crc); PutLe32(&b, (unsigned int)p.segs[k].bytes.size()); }
    for (size_t k = 0; k < p.segs.size(); ++k) b.insert(b.end(), p.segs[k].bytes.begin(), p.segs[k].bytes.end());
    return b;
}
inline bool BundleDecode(const std::vector<char>& b, std::string* name, LogPack* p)
{
    size_t at = 0;
    if (b.size() < 12 || GetLe32(&b[0]) != kBundleMagic || GetLe32(&b[4]) != 1u) return false;
    const unsigned int nl = GetLe32(&b[8]);
    at = 12;
    if (nl > kNameMaxBytes || b.size() - at < (size_t)nl + 24) return false;
    name->assign(&b[at], (size_t)nl);
    at += nl;
    p->rawTotal = (unsigned long long)GetLe32(&b[at]) | ((unsigned long long)GetLe32(&b[at + 4]) << 32);
    p->rawDropped = (unsigned long long)GetLe32(&b[at + 8]) | ((unsigned long long)GetLe32(&b[at + 12]) << 32);
    p->ipsScrubbed = GetLe32(&b[at + 16]);
    const unsigned int ns = GetLe32(&b[at + 20]);
    at += 24;
    if (ns > 100000u || (b.size() - at) / 12 < ns) return false;
    std::vector<Seg> segs(ns);
    std::vector<unsigned int> clen(ns);
    unsigned long long sum = 0;
    for (unsigned int k = 0; k < ns; ++k)
    {
        segs[k].rawLen = GetLe32(&b[at]); segs[k].crc = GetLe32(&b[at + 4]); clen[k] = GetLe32(&b[at + 8]);
        sum += clen[k];
        at += 12;
    }
    if (sum != (unsigned long long)(b.size() - at)) return false;
    for (unsigned int k = 0; k < ns; ++k)
    {
        if (clen[k] < 4) return false;
        segs[k].bytes.assign((const unsigned char*)&b[at], (const unsigned char*)&b[at] + clen[k]);
        /* every segment ends with the sync marker, so the kept ones can be joined */
        const std::vector<unsigned char>& s = segs[k].bytes;
        if (s[s.size() - 4] != 0x00 || s[s.size() - 3] != 0x00 || s[s.size() - 2] != 0xFF || s[s.size() - 1] != 0xFF) return false;
        at += clen[k];
    }
    p->segs.swap(segs);
    return true;
}
/* T-1401 2b: is the asker still owed something by this game? Its last reply said 'sending' and its log is not all here, or 'queued'
   (place 1..4) - or it sent parts with no reply and they are not all here. */
inline bool ReplyStillOwed(unsigned int lastCode, unsigned int lastDetail, bool partsStarted, bool logComplete)
{
    if (logComplete) return false;
    if (lastCode == (unsigned int)kReplySending) return true;
    if (lastCode == (unsigned int)kReplyQueued) return lastDetail != 0;
    return lastCode == 0 && partsStarted;
}
/* The wait for nearby answers is over: kNearbyTotalMs since the ask, or kNearbyFirstMs since it with no game still owing its
   log (`owed` = games for which ReplyStillOwed holds). Replies are collected for the first kNearbyFirstMs either way. */
inline bool NearbyWaitOver(unsigned int sinceAskMs, int owed)
{
    if (sinceAskMs >= kNearbyTotalMs) return true;
    return sinceAskMs >= kNearbyFirstMs && owed <= 0;
}
/* One game's part in the 'Nearby players:' note. firstCode / lastCode 0 = no reply; logState 0 = no part, 1 = its log is here and
   read, 2 = parts came but not all of them, or they could not be read. */
struct NearbyReply
{
    unsigned int slot;
    std::string name;
    unsigned int firstCode, firstDetail, lastCode, lastDetail;
    int logState;
    NearbyReply() : slot(0), firstCode(0), firstDetail(0), lastCode(0), lastDetail(0), logState(0) {}
};
inline std::string NoteNum(unsigned long long v) { char b[32]; std::sprintf(b, "%llu", v); return b; }
/* What one replier did, in the report's words. */
inline std::string NearbyReplyText(const NearbyReply& r)
{
    std::string pre;
    if (r.firstCode == (unsigned int)kReplyQueued && r.firstDetail != 0 && r.lastCode != (unsigned int)kReplyQueued)
        pre = "busy, queued (place " + NoteNum(r.firstDetail) + "), then ";
    switch (r.lastCode)
    {
    case kReplySending:
        if (r.logState == 1) return pre + "answered - its log is attached (" + NoteNum(r.lastDetail) + " bytes before packing)";
        if (r.logState == 2) return pre + "answered, but its log did not all arrive or could not be read within " + NoteNum(kNearbyTotalMs / 1000u) + " s - left out";
        return pre + "said it was sending, but no part of its log arrived within " + NoteNum(kNearbyTotalMs / 1000u) + " s";
    case kReplyQueued:
        if (r.lastDetail == 0) return "busy, its queue of " + NoteNum(kAnswerQueueMax) + " waiting asks full - not answered";
        return "busy, queued (place " + NoteNum(r.lastDetail) + ") - its turn did not come within " + NoteNum(kNearbyTotalMs / 1000u) + " s";
    case kReplyAnsweredYou:
        return pre + "answered you " + NoteNum(r.lastDetail) + " s ago - not sent again (one answer per player a minute)";
    case kReplyLogUnreadable:
        return pre + "its log could not be read";
    case kReplyNotLoaded:
        return pre + "has this part of the map only in its outer ring, not loaded - not asked to send";
    default:
        break;
    }
    if (r.logState == 1) return "answered - its log is attached";
    if (r.logState == 2) return "its log did not all arrive or could not be read - left out";
    return "no answer";
}
/* The whole 'Nearby players:' note: the asked sector, then every replier (and every game whose parts came) with what it did, then
   HOW MANY other players in the world did not reply - counted, never named (most were never asked: not near this part of the map). */
inline std::string NearbyNoteText(int sx, int sy, const std::vector<NearbyReply>& replies, unsigned int silentCount)
{
    std::string n = "asked (sector " + NoteNum((unsigned long long)(sx < 0 ? 0 : sx)) + "," + NoteNum((unsigned long long)(sy < 0 ? 0 : sy)) + ")";
    if (replies.empty()) n += "; no game replied within " + NoteNum(kNearbyFirstMs / 1000u) + " s";
    for (size_t i = 0; i < replies.size(); ++i)
        n += "; slot " + NoteNum(replies[i].slot) + (replies[i].name.empty() ? std::string() : " (" + replies[i].name + ")") + ": " + NearbyReplyText(replies[i]);
    if (silentCount != 0) n += "; " + NoteNum(silentCount) + (silentCount == 1 ? " other player" : " other players") + " in the world: no answer";
    return n;
}

/* ---------------------------------------------------------------------------------------------------------------------
   AN ANSWERING GAME'S MANNERS. Its answer travels on the same guaranteed world-server link as its own play, so:
     - the next part goes only when kPartGapMs have passed since the last one AND the link holds at most kAnswerQueueRoomBytes
       not yet delivered (`queueKnown` = the link can say; one that cannot keeps the plain gap) - the answer uses a link that is
       nearly idle and waits behind play instead of piling up in front of it;
     - an answer still going kNearbyTotalMs after its ask arrived reaches nobody (the asker stopped waiting at least that long
       ago, since it counts from sending) and stops - the message pair has no cancel, so this is also where a cancelled
       report's answers end;
     - one asking slot is answered at most once in kAnswerSlotGapMs (`answeredBefore` = that slot has had an answer since this
       game started, `sinceMs` = since that answer began), so a game that asks again and again cannot keep the link busy;
     - a refused ask is logged at most once in kRefusalLogGapMs; the line counts the refusals since the previous one.
   ------------------------------------------------------------------------------------------------------------------ */
inline bool AnswerPartDue(unsigned int sinceLastMs, bool queueKnown, long long queuedBytes)
{
    if (sinceLastMs < kPartGapMs) return false;
    return !queueKnown || queuedBytes <= kAnswerQueueRoomBytes;
}
inline bool AnswerExpired(unsigned int sinceAskMs) { return sinceAskMs >= kNearbyTotalMs; }
inline bool AskerMayBeAnswered(bool answeredBefore, unsigned int sinceMs) { return !answeredBefore || sinceMs >= kAnswerSlotGapMs; }
inline bool RefusalLogDue(bool loggedBefore, unsigned int sinceMs) { return !loggedBefore || sinceMs >= kRefusalLogGapMs; }
/* A player's name as a zip folder name: path and control characters become '-', at most 24 bytes, never empty. */
inline std::string SafeName(const std::string& s)
{
    std::string o;
    for (size_t i = 0; i < s.size() && o.size() < 24; ++i)
    {
        const unsigned char c = (unsigned char)s[i];
        if (c < 0x20 || c == 0x7F || c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' || c == '|')
            o += '-';
        else o += (char)c;
    }
    while (!o.empty() && (o[o.size() - 1] == ' ' || o[o.size() - 1] == '.')) o.erase(o.size() - 1);
    return o.empty() ? std::string("player") : o;
}

/* T-885 piece 1 (privacy): the players' own records at the top of the world server's folder ("own", src/common/ownrecwire.h) are never
   listed among its files, so another player's records never reach a bug report - whatever the entry's attributes say */
inline bool OwnRecName(const std::string& name)
{
    std::string l;
    for (std::string::size_type i = 0; i < name.size(); ++i) { const char c = name[i]; l += (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }
    return l == "own" || l.compare(0, 4, "own\\") == 0 || l.compare(0, 4, "own/") == 0;
}

}   /* namespace coopbug */

#endif
