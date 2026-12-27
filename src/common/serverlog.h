/* src/common/serverlog.h - THE WORLD SERVER'S LOG IN A PLAYER'S BUG REPORT: every decision of it that needs no window, file or network.
 *
 * A player's report opens a thread at the report service. The reporter's game then sends that thread's number to the world server it
 * plays on (REPORT_THREAD, below), and the world server uploads the newest part of its own log into that thread, scrubbed as every
 * log is. The log never passes through a player's game, so nobody who plays there sees it. Neither side shows a player anything about
 * it: the outcome is one line in the world server's log, and the game's own steps are lines in the game's log.
 *
 * Who runs what:
 *   the game (bugreport.cpp)      ReportHoldsServerLog, WaitingDecide, ReportThreadEncode
 *   the world server (store_main) ReportThreadDecode, RelayChoice, Gate, BuildServerZip
 *   both                          the sending (reportsend.h), the scrub, the zip and the retry rule (bugreport.h)
 *
 * Pure: no global state, no system call. C++03 (VS2010 v100).
 */
#ifndef SW_COMMON_SERVERLOG_H
#define SW_COMMON_SERVERLOG_H

#include <cstddef>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include "bugreport.h"

namespace srvlog {

/* ---------------------------------------------------------------------------------------------------------------------
   REPORT_THREAD (up only; part of store protocol 228): {u32 version 1, u32 flags, 16-byte report label, u64 thread} = 32 bytes.
   flags bit 0 = the report went to a TEST report service (the game's test settings chose it); every other bit must be 0. A label of
   zeros is no label. A thread is a Discord id: at least 17 digits, at most 2^63 - 1. Anything else is not read at all.
   ------------------------------------------------------------------------------------------------------------------ */
const unsigned int kMsgReportThread = 116;
const unsigned int kReportThreadVersion = 1;
const unsigned int kReportThreadTest = 1;
const size_t kReportThreadBytes = 4 + 4 + coopbug::kLogLabelBytes + 8;
const unsigned long long kThreadMin = 10000000000000000ull, kThreadMax = 9223372036854775807ull;
struct ReportThread
{
    unsigned char label[coopbug::kLogLabelBytes];
    unsigned long long thread;
    int test;
    ReportThread() : thread(0), test(0) { std::memset(label, 0, sizeof(label)); }
};
inline bool ReportThreadOk(const ReportThread& t)
{
    if (t.thread < kThreadMin || t.thread > kThreadMax) return false;
    for (size_t i = 0; i < coopbug::kLogLabelBytes; ++i) if (t.label[i] != 0) return true;
    return false;
}
/* false (nothing written) = the label or the thread is not of the form the world server reads */
inline bool ReportThreadEncode(std::vector<char>* b, const ReportThread& t)
{
    if (b == 0 || !ReportThreadOk(t)) return false;
    b->clear();
    coopbug::PutLe32(b, kReportThreadVersion);
    coopbug::PutLe32(b, t.test != 0 ? kReportThreadTest : 0u);
    b->insert(b->end(), (const char*)t.label, (const char*)t.label + coopbug::kLogLabelBytes);
    coopbug::PutLe32(b, (unsigned int)(t.thread & 0xFFFFFFFFull));
    coopbug::PutLe32(b, (unsigned int)(t.thread >> 32));
    return true;
}
inline bool ReportThreadDecode(const char* p, size_t n, ReportThread* out)
{
    if (p == 0 || out == 0 || n != kReportThreadBytes) return false;
    if (coopbug::GetLe32(p) != kReportThreadVersion) return false;
    const unsigned int flags = coopbug::GetLe32(p + 4);
    if ((flags & ~kReportThreadTest) != 0) return false;
    ReportThread t;
    t.test = (flags & kReportThreadTest) != 0 ? 1 : 0;
    std::memcpy(t.label, p + 8, coopbug::kLogLabelBytes);
    t.thread = (unsigned long long)coopbug::GetLe32(p + 8 + coopbug::kLogLabelBytes)
               | ((unsigned long long)coopbug::GetLe32(p + 12 + coopbug::kLogLabelBytes) << 32);
    if (!ReportThreadOk(t)) return false;
    *out = t;
    return true;
}

/* ---------------------------------------------------------------------------------------------------------------------
   WHICH REPORT SERVICE A WORLD SERVER MAY USE. A world server is in test mode when it was started with --bugrelay-local, whatever
   value came with it; it then knows only the service on this computer (127.0.0.1) and never the real one, and with no usable port it
   uploads nothing. A normal world server knows only the real one, and refuses a report a test game marked. The two kinds never mix:
   a thread exists only at the service that made it.
   ------------------------------------------------------------------------------------------------------------------ */
const char* const kArgLocalRelay = "--bugrelay-local";   /* world-server option: <port 1..65535> of the test report service on 127.0.0.1 */
enum { kUseReal = 1, kUseLocal = 2, kRefuseTestGame = 3, kRefuseNotTestGame = 4, kRefuseNoPort = 5 };
inline int RelayChoice(int serverTest, int localPort, int gameTest)
{
    if (serverTest == 0) return gameTest != 0 ? kRefuseTestGame : kUseReal;
    if (localPort <= 0 || localPort > 65535) return kRefuseNoPort;
    return gameTest != 0 ? kUseLocal : kRefuseNotTestGame;
}
inline const char* RelayRefusalWords(int c)
{
    if (c == kRefuseTestGame) return "it comes from a game in test mode and this world server is not in test mode";
    if (c == kRefuseNotTestGame) return "this world server is in test mode and the game is not";
    if (c == kRefuseNoPort) return "this world server is in test mode with no usable port for the test report service";
    return "accepted";
}
/* the address of a choice; "" for every refusal */
inline std::string RelayAddressOf(int choice, int localPort)
{
    if (choice == kUseReal) return coopbug::RelayUrlFor(coopbug::kRelayReal);
    if (choice == kUseLocal && localPort > 0 && localPort <= 65535) return coopbug::RelayAddress(coopbug::kRelayTest, localPort);
    return std::string();
}
/* the option's value: digits only, 1..65535; anything else 0 */
inline int LocalPortParse(const char* v)
{
    if (v == 0 || v[0] == 0) return 0;
    long n = 0;
    for (const char* p = v; *p != 0; ++p)
    {
        if (*p < '0' || *p > '9') return 0;
        n = n * 10 + (long)(*p - '0');
        if (n > 65535) return 0;
    }
    return (int)n;
}

/* ---------------------------------------------------------------------------------------------------------------------
   HOW OFTEN. One upload at a time, one per player in ten minutes, six in an hour, each thread once. A player is his player id, so
   leaving and coming back changes nothing. An upload counts from the moment it is taken, however it ends. `nowMs` is the caller's
   clock and only ever rises.
   ------------------------------------------------------------------------------------------------------------------ */
const unsigned long long kPlayerGapMs = 10ull * 60ull * 1000ull, kHourMs = 60ull * 60ull * 1000ull;
const size_t kPerHour = 6, kThreadsKept = 1024;   /* 1024 threads at six an hour: at least a week */
enum { kGateTake = 0, kGateThreadDone = 1, kGateBusy = 2, kGatePlayerSoon = 3, kGateHourFull = 4 };
inline const char* GateWords(int r)
{
    if (r == kGateThreadDone) return "that thread already got this log";
    if (r == kGateBusy) return "another upload is running";
    if (r == kGatePlayerSoon) return "this player's last one was less than 10 minutes ago";
    if (r == kGateHourFull) return "six were sent in the last hour";
    return "taken";
}
struct Gate
{
    std::map<std::string, unsigned long long> byPlayer;   /* when each player's last one was taken */
    std::vector<unsigned long long> hour;                 /* when each one of the last hour was taken, oldest first */
    std::vector<unsigned long long> threads;              /* the threads taken, oldest first */
    int Ask(const std::string& player, unsigned long long thread, bool running, unsigned long long nowMs)
    {
        for (std::map<std::string, unsigned long long>::iterator it = byPlayer.begin(); it != byPlayer.end();)
        {
            if (nowMs - it->second >= kPlayerGapMs) byPlayer.erase(it++);
            else ++it;
        }
        while (!hour.empty() && nowMs - hour[0] >= kHourMs) hour.erase(hour.begin());
        for (size_t i = 0; i < threads.size(); ++i) if (threads[i] == thread) return kGateThreadDone;
        if (running) return kGateBusy;
        if (byPlayer.count(player) != 0) return kGatePlayerSoon;
        if (hour.size() >= kPerHour) return kGateHourFull;
        byPlayer[player] = nowMs;
        hour.push_back(nowMs);
        if (threads.size() >= kThreadsKept) threads.erase(threads.begin());
        threads.push_back(thread);
        return kGateTake;
    }
};
/* A refusal is logged at most once in kRefusalGapMs, so a game that repeats itself cannot fill the log; the next line tells how many
   were not written. */
const unsigned long long kRefusalGapMs = 10000;
struct RefusalLines
{
    int any;
    unsigned long long lastMs, unsaid;
    RefusalLines() : any(0), lastMs(0), unsaid(0) {}
    /* true = write this one; *before = how many were held back since the last line */
    bool Say(unsigned long long nowMs, unsigned long long* before)
    {
        if (any != 0 && nowMs - lastMs < kRefusalGapMs) { ++unsaid; return false; }
        *before = unsaid;
        any = 1; lastMs = nowMs; unsaid = 0;
        return true;
    }
};

/* ---------------------------------------------------------------------------------------------------------------------
   THE GAME'S SIDE: a thread that waits for its world. The link may be down when the service answers; the thread then waits in memory
   for at most kWaitMaxMs and goes out only when the world the report was made in lets this game in again. Another world never gets it.
   ------------------------------------------------------------------------------------------------------------------ */
const unsigned int kWaitMaxMs = 30u * 60u * 1000u;
const size_t kWaitingMax = 4;
enum { kWaitStill = 0, kWaitSend = 1, kWaitDrop = 2 };
inline int WaitingDecide(const std::string& wantedWorld, const std::string& admittedWorld, unsigned int ageMs)
{
    if (ageMs > kWaitMaxMs || wantedWorld.empty()) return kWaitDrop;
    return wantedWorld == admittedWorld ? kWaitSend : kWaitStill;
}
/* The report already carries the log of the world server this game plays on: `logPath` (the log of the world server this game started)
   is in the report's zip and lies in `serverDir`, the folder of the world server it is linked to ("" = not known). */
inline bool ReportHoldsServerLog(bool inZip, const std::string& logPath, const std::string& serverDir)
{
    if (!inZip || logPath.empty() || serverDir.empty()) return false;
    std::string dir = serverDir;
    while (!dir.empty() && coopbug::IsSepC(dir[dir.size() - 1])) dir.erase(dir.size() - 1);
    const size_t n = coopbug::FolderAt(logPath, 0, dir);
    if (n == 0) return false;
    const size_t file = coopbug::SepRun(logPath, n);
    return file > n && logPath.find_first_of("\\/", file) == std::string::npos;
}

/* ---------------------------------------------------------------------------------------------------------------------
   THE UPLOAD: the newest kLogReadMax bytes of the log, from a line's start, scrubbed and compressed; the zip at most kZipMax bytes.
   ------------------------------------------------------------------------------------------------------------------ */
const unsigned long long kLogReadMax = 20ull * 1024ull * 1024ull;
const unsigned int kZipMax = 5000000u, kZipSlack = 8192u;   /* the slack: report.txt and the zip's own bytes */
/* `raw` = the text as read, `total` / `dropped` = the file's size and the bytes before `raw`. The newest text that fits is kept, whole
   lines only (coopbug::PackLogNewest: newest part first, stops at the limit). False = `stop` was raised, or nothing fits: no zip. */
inline bool BuildServerZip(const std::string& raw, unsigned long long total, unsigned long long dropped, const coopbug::ScrubWords& words,
                           const std::string& logName, const std::string& head, unsigned int dosTime, unsigned int dosDate, unsigned int zipMax,
                           const volatile long* stop, std::vector<unsigned char>* zip, unsigned long long* keptBytes)
{
    zip->clear();
    *keptBytes = 0;
    if (raw.empty() || zipMax <= kZipSlack) return false;
    coopbug::LogPack p;
    p.rawTotal = total;
    p.rawDropped = dropped;
    if (!coopbug::PackLogNewest(raw, &p, zipMax - kZipSlack, &words, stop) || p.segs.empty()) return false;
    coopbug::ZipEntry e;
    e.name = logName;
    e.method = 8;
    unsigned long long rawLen = 0;
    coopbug::JoinPack(p, 0, &e.data, &rawLen, &e.crc);
    e.rawLen = (unsigned int)rawLen;
    std::string m = head + "\r\n" + logName + ": the world server's log, " + coopbug::ThreadText(p.rawTotal) + " bytes; "
                    + (p.rawDropped != 0 ? "its oldest " + coopbug::ThreadText(p.rawDropped) + " bytes are not included" : std::string("all of it")) + "\r\n";
    std::vector<coopbug::ZipEntry> es;
    es.push_back(coopbug::StoredEntry("report.txt", m));
    es.push_back(e);
    *zip = coopbug::BuildZip(es, dosTime, dosDate);
    if (zip->size() > zipMax) { zip->clear(); return false; }
    *keptBytes = rawLen;
    return true;
}

}   /* namespace srvlog */

#endif
