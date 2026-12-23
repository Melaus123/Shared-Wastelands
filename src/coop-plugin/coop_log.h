#pragma once
/* OUR OWN log file.

   DebugLog/ErrorLog: global functions, one overload for std::string and one for std::wstring each, defined in
   this DLL (coop_log.cpp).

   Where: <folder of SharedWastelands.dll>\shared_wastelands_log.txt (mods\Shared Wastelands\shared_wastelands_log.txt), created
   fresh at the first log call of each game run. Just before that, the earlier launches' logs move one place older
   (shared_wastelands_log.1.txt is the previous launch, .2.txt the one before; src/common/logrotate.h), so a crashed
   launch's log survives the next start. RE_Kenshi_log.txt no longer receives our lines.

   Line format (tools rely on the tag, the "Error " prefix and the shape):
       <sec>.<msec> KenshiCoop: <message>CRLF
       Error <sec>.<msec> KenshiCoop: <message>CRLF
   time = milliseconds since this DLL's first log call. Every '\n' inside a message becomes CRLF.
   Each line is ONE WriteFile straight to the OS (no library buffer),
   so every line written before a game crash is in the file. The caller's text is copied BEFORE the lock is
   taken (a fault in a corrupt string cannot leave the lock held); under the lock only the timestamp and the
   write happen, so lines from different threads never interleave and stay in time order. If the file cannot
   be opened, that line is dropped silently and the next line tries to open it again. */

#include <string>
#include "../common/logbudget.h"   /* the release build's quiet-logging gate */

void DebugLog(const std::wstring& message);
void DebugLog(const std::string& message);
void DebugLog(const char* message);
void ErrorLog(const std::wstring& message);
void ErrorLog(const std::string& message);
void ErrorLog(const char* message);
/* T-1374 (crashwatch.cpp): the [CRASH] line, written from inside a crash handler - no allocation, no C runtime call, one
   WriteFile, the log lock taken only if it comes free within about 50 ms. The caller's buffer `buf` (cap bytes) holds the
   line's text (textLen bytes) after kCrashLinePrefixGap free bytes, which take the "Error <time> KenshiCoop: " prefix; CRLF
   goes after the text (cut to fit cap). ANY THREAD. */
enum { kCrashLinePrefixGap = 48 };   /* "Error " + up to 24 time characters + " KenshiCoop: " = at most 43 */
void CrashLogWriteRaw(char* buf, size_t cap, size_t textLen);
/* T-1374: once per process, after the address table is read: Kenshi's crash zip in its save root (`saveRoot`, "" = not known)
   copied into the entry the start-up's crash keep made, when better than what it holds. With the save root not known and
   !last it waits (nothing done, "" returned) for the call at the first world load (last = true). The [CRASHKEEP] line, or "". */
std::string CrashKeepSaveRootLook(const std::wstring& saveRoot, bool last);

/* T-461: the path of this launch's log (copy 0) or of an earlier launch's kept copy (1 = the previous launch;
   src/common/logrotate.h), beside SharedWastelands.dll; empty when the DLL's folder cannot be read. ANY THREAD. */
std::wstring LogFilePath(int copy);

/* The path of one part of a launch's log (src/common/logrotate.h: cooplogrot::kPartCurrent / kPartStart / kPartPrev): the
   current part is LogFilePath(copy); ".start" holds the launch's opening 2 MB and ".prev" the part before the current one,
   once the log has grown that far. Empty when the DLL's folder cannot be read. ANY THREAD. */
std::wstring LogPartPath(int copy, int part);

/* THE BUILD LABEL: "DEV build" (built with build.bat dev - SW_DEV_BUILD, the test probes compiled in) or "release build". The
   log's first line and the bug report's report.txt carry it. */
const char* LogBuildLabel();

/* QUIET LOGGING (src/common/logbudget.h: up to 5 full lines per key, one more back every 12 s, then one count line a minute).
   QuietLogDecide: what to do with one line - kLogGateWrite = write it in full; kLogGateRecord = it is held and its family is one
   the recent-lines record keeps (src/common/heldlines.h RecordedFamily): build its text and hand it to HeldLineKeep;
   kLogGateDrop = it is held: build nothing. When the gate holds back lines this writes the one count line itself ("<family>
   [<keyText>]: n more lines like this in the last s s were not written"). QuietLogPass: the same test, true = write in full (a
   line it holds is not kept in the record). ANY THREAD (a gate shared by two threads can only miscount). */
enum { kLogGateDrop = 0, kLogGateWrite = 1, kLogGateRecord = 2 };
int QuietLogDecide(swlogbudget::Gate* gate, const char* family, unsigned long long key, const char* keyText);
bool QuietLogPass(swlogbudget::Gate* gate, const char* family, unsigned long long key, const char* keyText);
/* THE RECENT HELD-BACK LINES (src/common/heldlines.h). HeldLineKeep: one held line's text, kept in memory with its time for 5
   minutes (8 MB of text at most, the oldest dropped first). LogHeldLinesSection: the newest of them (3 MB at most) written to the
   end of this launch's log as one section between a header and a footer line, no other thread's line inside it - called once per
   bug report, before the report reads the log (bugreport.cpp RunJob). CrashLogWriteHeld: the same from inside a crash handler
   (crashwatch.cpp), once per process, on the full [CRASH] road only: no allocation, no C runtime call, the log lock tried once
   for the whole section (50 tries with Sleep(1) between: at most about 0.8 s at Windows' default timer tick). LogHeldFields: fields for the [DRIFT] REPORT line - " logHeld=<lines a gate held> logRefilled=<full lines the refill gave
   back> heldKept=<lines kept> heldDropped=<past 5 min>+<for the memory ceiling> heldBytes=<text kept now> heldSections=<at a
   bug report>+<at a crash>". ANY THREAD. */
void HeldLineKeep(const std::string& text);
void HeldLineKeep(const char* text);
void HeldLineKeep(const std::wstring& text);
void LogHeldLinesSection();
void CrashLogWriteHeld();
std::string LogHeldFields();
/* Writes one count line for every key of every gate QuietLogPass has seen that holds lines back (the count since its last line).
   periodic = true: at most once a minute (the soak tick calls it every frame); false: now (before a bug report is packed, and at
   the game's exit), and then also the newest line every SW_CHANGEDN slot held back (T-879). ANY THREAD. */
void QuietLogFlush(bool periodic);

/* T-879 - A TIMED REPORT LINE WRITTEN ONLY WHEN IT CHANGED (the release build). ChangedLogSlot: one per line, a zero-initialised
   static the caller keeps (plain data: no constructor or destructor runs). ChangedLogPass(slot, key, text): true = write the line
   now (`key` differs from the key of the line this slot last wrote, or it wrote none); false = `key` is the same - the line is not
   written and `text` is kept, and QuietLogFlush(false) (before a bug report is packed, and at the game's exit) writes the newest
   text kept. key = the line's text, or the text without a figure that moves every time (a window length). ANY THREAD.
   SW_CHANGEDN(slot, key, text): the test as a condition - always true in the DEV build (every line, the key not built); in the
   release build ChangedLogPass. */
struct ChangedLogSlot
{
    unsigned long long keyHash;   /* the key of the line last written */
    long wrote;                   /* 1 once a line was written */
    long registered;              /* 1 once QuietLogFlush can reach it */
    std::string* held;            /* the newest text not written (made at first use, never freed) */
    unsigned long lastMs;         /* IntervalLogPass: GetTickCount of the line last written */
};
bool ChangedLogPass(ChangedLogSlot* slot, const std::string& key, const std::string& text);
#ifdef SW_DEV_BUILD
#define SW_CHANGEDN(slot, key, text) ((void)(slot), true)
#else
#define SW_CHANGEDN(slot, key, text) (ChangedLogPass(&(slot), (key), (text)))
#endif

/* T-879 - A TIMED REPORT LINE WRITTEN AT MOST ONCE PER gapMs (the release build). IntervalLogPass(slot, gapMs, text): true = write
   the line now (the slot wrote none yet, or its last line is gapMs or more old); false = the line is not written and `text` is kept,
   and QuietLogFlush(false) (before a bug report is packed, and at the game's exit) writes the newest text kept. ANY THREAD.
   SW_INTERVALN(slot, gapMs, text): the test as a condition - always true in the DEV build (every line); in the release build
   IntervalLogPass. kReleaseReportGapMs: the release build's gap for the timed [TALK] REPORT and [SAVE] hb lines (10 minutes). */
const unsigned int kReleaseReportGapMs = 600000;
bool IntervalLogPass(ChangedLogSlot* slot, unsigned int gapMs, const std::string& text);
#ifdef SW_DEV_BUILD
#define SW_INTERVALN(slot, gapMs, text) ((void)(slot), true)
#else
#define SW_INTERVALN(slot, gapMs, text) (IntervalLogPass(&(slot), (gapMs), (text)))
#endif

/* SW_DEVLOG(msg): a test probe's line, compiled into the DEV build only - in the release build neither the line nor its text
   is built. SW_QUIETLOG(gate, family, key, keyText, msg): a repeating line - every line in the DEV build; in the release build
   up to 5 per key a minute in full, then one count line per minute (QuietLogDecide); the text is built only for a line written
   or for a held line the recent-lines record keeps.
   SW_DEVLOG_OR_FAIL(failed, msg): a probe line that also reports a failure or a refusal - every line in the DEV build; in the
   release build written whenever `failed` is true (a failure is never a DEV-only line), its text built only then. */
#ifdef SW_DEV_BUILD
#define SW_DEVLOG(msg) DebugLog(msg)
#define SW_DEVLOG_OR_FAIL(failed, msg) DebugLog(msg)
#define SW_QUIETLOG(gate, family, key, keyText, msg) DebugLog(msg)
#else
#define SW_DEVLOG(msg) ((void)0)
#define SW_DEVLOG_OR_FAIL(failed, msg) do { if (failed) DebugLog(msg); } while (0)
#define SW_QUIETLOG(gate, family, key, keyText, msg) do { const int sw_gate_ = QuietLogDecide(&(gate), (family), (key), (keyText)); \
    if (sw_gate_ == kLogGateWrite) DebugLog(msg); else if (sw_gate_ == kLogGateRecord) HeldLineKeep(msg); } while (0)
#endif

/* SW_RATELOG(gate, family, key, keyText, msg): a repeating line held to about 5 full lines per key a minute, in BOTH builds (the
   gate of SW_QUIETLOG: up to 5 full lines per key, one more back every 12 s, then one count line a minute). A held line of a
   recorded family (src/common/heldlines.h RecordedFamily) has its text built and kept in the recent-lines record; a held line of
   any other family has no text built. `gate`: a static swlogbudget::Gate of the call site's own (zeroed data, one per site);
   `family`: a literal starting with the line's tag ("[KNOCK] knock"); `key`: 0 for one count for the whole site, or a number or
   swlogbudget::KeyOf(text) to give each thing its own lines (`keyText` names it in the count line, or 0; SW_UIDKEY when the key
   is a character's uid: the count line says uid=<decimal>, as the site's own lines do).
   A site with a cap for the whole run converts like this:
       static unsigned int s_n = 0;   ...   if (++s_n <= 16) DebugLog("[KNOCK] knock " + ...);
   becomes
       static swlogbudget::Gate s_qK2Knock;   ...   SW_RATELOG(s_qK2Knock, "[KNOCK] knock", 0, 0, "[KNOCK] knock " + ...);
   A site that builds its text in several statements, or writes with ErrorLog, uses the function form:
       const int d = QuietLogDecide(&s_qK2Knock, "[KNOCK] knock", 0, 0);
       if (d != kLogGateDrop) { std::string t = ...; if (d == kLogGateWrite) ErrorLog(t); else HeldLineKeep(t); }
   A counter the site also prints elsewhere (a REPORT field) stays and still counts every line; only the write goes through the
   gate. A site whose line is a test probe's (SW_DEVLOG) stays as it is. */
#define SW_UIDKEY "\x01uid"   /* keyText: the key is a character's uid (swlogbudget::kUidMark) */
#define SW_RATELOG(gate, family, key, keyText, msg) do { const int sw_gate_ = QuietLogDecide(&(gate), (family), (key), (keyText)); \
    if (sw_gate_ == kLogGateWrite) DebugLog(msg); else if (sw_gate_ == kLogGateRecord) HeldLineKeep(msg); } while (0)

/* T-1546 d - the helpers of a converted site that decides once and writes later. RateLogOut / RateLogErr(d, text): the write of a
   line QuietLogDecide answered `d` for - kLogGateWrite: written in full (DebugLog / ErrorLog); kLogGateRecord: kept in the
   recent-lines record (HeldLineKeep); kLogGateDrop: nothing. A site with a limit for the whole run converts the same way when its
   test and its write are apart:
       if (++s_n <= 16) { ...; DebugLog(t); }   becomes   if (const int sw_qd = QuietLogDecide(&s_q, "[KNOCK] knock", 0, 0)) { ...; RateLogOut(sw_qd, t); }
   LogKeyOf / LogKeyText: a gate key and its count-line name from a text subject (a box key, an area, a town id). LogKindKey: the
   key of a line handed over as text alone (a file's shared line writer): its words up to the first digit, quote, '=' or '('
   after its tag, so each kind of line has its own lines a minute. ANY THREAD. */
inline void RateLogOut(int d, const std::string& t) { if (d == kLogGateWrite) DebugLog(t); else if (d == kLogGateRecord) HeldLineKeep(t); }
inline void RateLogOut(int d, const char* t) { if (d == kLogGateWrite) DebugLog(t); else if (d == kLogGateRecord) HeldLineKeep(t); }
inline void RateLogOut(int d, const std::wstring& t) { if (d == kLogGateWrite) DebugLog(t); else if (d == kLogGateRecord) HeldLineKeep(t); }
inline void RateLogErr(int d, const std::string& t) { if (d == kLogGateWrite) ErrorLog(t); else if (d == kLogGateRecord) HeldLineKeep(t); }
inline void RateLogErr(int d, const char* t) { if (d == kLogGateWrite) ErrorLog(t); else if (d == kLogGateRecord) HeldLineKeep(t); }
inline void RateLogErr(int d, const std::wstring& t) { if (d == kLogGateWrite) ErrorLog(t); else if (d == kLogGateRecord) HeldLineKeep(t); }
inline unsigned long long LogKeyOf(const std::string& s) { return swlogbudget::KeyOf(s.c_str()); }
inline unsigned long long LogKeyOf(const char* s) { return swlogbudget::KeyOf(s); }
inline const char* LogKeyText(const std::string& s) { return s.c_str(); }
inline const char* LogKeyText(const char* s) { return s; }
inline unsigned long long LogKindKey(const char* text)
{
    if (text == 0 || text[0] == 0) return 0;
    const char* p = text;
    if (*p == '[') { while (*p != 0 && *p != ']') ++p; }
    while (*p != 0 && !(*p >= '0' && *p <= '9') && *p != '\'' && *p != '"' && *p != '=' && *p != '(') ++p;
    unsigned long long h = 1469598103934665603ull;
    for (const unsigned char* q = (const unsigned char*)text; q < (const unsigned char*)p; ++q) { h ^= *q; h *= 1099511628211ull; }
    return h == 0 ? 1 : h;
}
inline unsigned long long LogKindKey(const std::string& text) { return LogKindKey(text.c_str()); }

/* T-910 - SW_FIRSTLOG(counter, n, msg): a repeating line whose count is on a REPORT line already - every line in the DEV build; in
   the release build the first n (swlogbudget::FirstLines on `counter`, an unsigned int the caller keeps), then none. SW_FIRSTN(counter,
   n): the same test as a condition (always true in the DEV build). The text is built only for a line written. */
#ifdef SW_DEV_BUILD
#define SW_FIRSTN(counter, n) ((void)(counter), true)
#define SW_FIRSTLOG(counter, n, msg) do { (void)(counter); DebugLog(msg); } while (0)
#else
#define SW_FIRSTN(counter, n) (swlogbudget::FirstLines(&(counter), (n)))
#define SW_FIRSTLOG(counter, n, msg) do { if (swlogbudget::FirstLines(&(counter), (n))) DebugLog(msg); } while (0)
#endif

/* T-910 - THE [KEEPER] LINES OF THIS LAUNCH, for the bug report's keeper-lines.txt: every line written whose text starts "[KEEPER]"
   is also kept in memory (src/common/linekeep.h: the first 50 and the newest 200), so a cut of the log file cannot lose them.
   Returns them as one text in time order (empty when there are none) and sets *seen to how many such lines this launch wrote.
   ANY THREAD. */
std::string LogKeeperLinesText(unsigned long long* seen);
