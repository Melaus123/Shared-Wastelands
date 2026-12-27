/* src/common/reportsend.h - THE WINDOWS SIDE OF SENDING A REPORT, one copy for the game (bugreport.cpp: a player's report, a friend's
 * logs) and the world server (store_main.cpp: its own log): the read of a log's newest part and the HTTPS post. What a report holds,
 * its scrub, its zip, its form and the retry rule are in bugreport.h.
 *
 * No global state: every call works on what it is handed, so it may run on any thread. The posts are synchronous (WinHTTP): the
 * caller gives them a worker thread of their own. Include after <Windows.h>. C++03 (VS2010 v100).
 */
#ifndef SW_COMMON_REPORTSEND_H
#define SW_COMMON_REPORTSEND_H

#include <windows.h>
#include <winhttp.h>
#pragma comment(lib, "winhttp.lib")
#ifndef WINHTTP_OPTION_SECURE_PROTOCOLS
#define WINHTTP_OPTION_SECURE_PROTOCOLS 84
#endif
#ifndef WINHTTP_QUERY_RETRY_AFTER
#define WINHTTP_QUERY_RETRY_AFTER 36
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1 0x00000080
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1 0x00000200
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 0x00000800
#endif

#include <cstring>
#include <string>
#include <vector>
#include "bugreport.h"
#include "names.h"   /* the HTTP user agent */

namespace reportsend {

/* The newest `window` bytes of a file as it is now (a log being written is read up to its size at the moment it is opened),
   starting after a line end when the start was cut. */
inline bool ReadTail(const std::wstring& path, unsigned long long window, std::string* out, unsigned long long* total,
                     unsigned long long* dropped, long long* lastWriteSec)
{
    out->clear(); *total = 0; *dropped = 0; if (lastWriteSec) *lastWriteSec = 0;
    HANDLE h = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                             FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; sz.QuadPart = 0;
    FILETIME wt; std::memset(&wt, 0, sizeof(wt));
    if (!::GetFileSizeEx(h, &sz)) { ::CloseHandle(h); return false; }
    if (lastWriteSec && ::GetFileTime(h, NULL, NULL, &wt)) *lastWriteSec = (long long)((((unsigned long long)wt.dwHighDateTime << 32) | wt.dwLowDateTime) / 10000000ull);
    const unsigned long long size = (unsigned long long)sz.QuadPart;
    const unsigned long long start = coopbug::TailStart(size, window);
    LARGE_INTEGER at; at.QuadPart = (LONGLONG)start;
    if (start > 0 && !::SetFilePointerEx(h, at, NULL, FILE_BEGIN)) { ::CloseHandle(h); return false; }
    out->resize((size_t)(size - start));
    size_t got = 0;
    while (got < out->size())
    {
        DWORD want = (DWORD)((out->size() - got) > (4u << 20) ? (4u << 20) : (out->size() - got)), n = 0;
        if (!::ReadFile(h, &(*out)[got], want, &n, NULL) || n == 0) break;
        got += n;
    }
    ::CloseHandle(h);
    out->resize(got);
    *total = size;
    *dropped = start;
    if (start > 0)
    {
        const size_t off = coopbug::WindowStart(out->data(), out->size());
        out->erase(0, off);
        *dropped += off;
    }
    return true;
}
inline std::wstring Widen(const std::string& s)
{
    if (s.empty()) return std::wstring();
    const int n = ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), NULL, 0);
    if (n <= 0) return std::wstring();
    std::wstring w((size_t)n, L'\0');
    ::MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), &w[0], n);
    return w;
}
/* WinHTTP's secure-failure report. Registered on the request for WINHTTP_CALLBACK_FLAG_SECURE_FAILURE only; the session is
   synchronous, so it runs on PostTo's own thread inside WinHttpSendRequest. dwContext = the address of PostTo's local flags DWORD
   (passed to WinHttpSendRequest); it touches only that. */
inline void CALLBACK OnSecureFailure(HINTERNET, DWORD_PTR ctx, DWORD status, LPVOID info, DWORD infoLen)
{
    if (status == WINHTTP_CALLBACK_STATUS_SECURE_FAILURE && ctx != 0 && info != 0 && infoLen >= sizeof(DWORD))
        *(DWORD*)ctx |= *(const DWORD*)info;
}
/* what one post got back - the Windows error (0 = an answer came), the answer's status, its Retry-After in seconds (0 = none), its
   first 4096 bytes of text, and relayErr (coopbug::kErrNoRelay / kErrBadRelay: the address itself was refused). */
struct PostOut
{
    int winErr, status, retryAfterSec, relayErr;
    std::string reply;
    PostOut() : winErr(0), status(0), retryAfterSec(0), relayErr(0) {}
};
/* ENDING A POST FROM ANOTHER THREAD. A post waits inside WinHTTP for up to half a minute; closing its request handle ends that wait
   (WinHttpCloseHandle's documented use). The handle has one owner at a time: the post, until Cancel takes it - so it is closed once.
   After Cancel no new request is held. Cancel itself calls into WinHTTP: a thread that must not wait has another thread call it. */
struct PostCancel
{
    CRITICAL_SECTION cs;
    HINTERNET held;
    int cancelled;
    PostCancel() : held(0), cancelled(0) { ::InitializeCriticalSection(&cs); }
    ~PostCancel() { ::DeleteCriticalSection(&cs); }
    bool Hold(HINTERNET r)     /* the post's thread: false = cancelled already, the handle stays the caller's */
    {
        ::EnterCriticalSection(&cs);
        const bool ok = cancelled == 0;
        if (ok) held = r;
        ::LeaveCriticalSection(&cs);
        return ok;
    }
    bool Release()             /* the post's thread: true = the handle is still the caller's to close */
    {
        ::EnterCriticalSection(&cs);
        const bool mine = held != 0;
        held = 0;
        ::LeaveCriticalSection(&cs);
        return mine;
    }
    void Cancel()              /* any other thread */
    {
        ::EnterCriticalSection(&cs);
        cancelled = 1;
        const HINTERNET r = held;
        held = 0;
        ::LeaveCriticalSection(&cs);
        if (r != 0) ::WinHttpCloseHandle(r);
    }
private:
    PostCancel(const PostCancel&);
    PostCancel& operator=(const PostCancel&);
};
typedef void (*PostProgressFn)(void* ctx, int percent);
/* 1 answered 2xx; 0 failed (*o says why); -1 stopped by `stop`. *trace = the step it ended in, its times and the bytes handed to
   Windows (coopbug::SendTraceText), for the log line. `cancel` (may be 0) lets another thread end it at any point; `progress` (may be
   0) is told the percent handed over after each piece. */
inline int PostTo(const std::string& url, volatile long* stop, PostCancel* cancel, PostProgressFn progress, void* progressCtx,
                  const std::string& boundary, const std::vector<unsigned char>& body, PostOut* o, std::string* trace)
{
    o->winErr = 0; o->status = 0; o->retryAfterSec = 0; o->relayErr = 0; o->reply.clear();
    const DWORD t0 = ::GetTickCount();
    DWORD tStep = t0;
    int step = coopbug::kStepOpen;
    size_t sent = 0;
    *trace = coopbug::SendTraceText(step, 0, 0, 0, (unsigned long)body.size());
    if (url.empty()) { o->relayErr = coopbug::kErrNoRelay; return 0; }
    /* HTTPS only: the report carries the players' logs and their words */
    const std::wstring wurl = Widen(url);
    URL_COMPONENTS uc; std::memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = (DWORD)-1; uc.dwHostNameLength = (DWORD)-1; uc.dwUrlPathLength = (DWORD)-1; uc.dwExtraInfoLength = (DWORD)-1;
    if (!::WinHttpCrackUrl(wurl.c_str(), (DWORD)wurl.size(), 0, &uc) || uc.lpszHostName == 0 || uc.dwHostNameLength == 0)
    { o->relayErr = coopbug::kErrBadRelay; return 0; }
    const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    /* plain HTTP only to the local TEST service of the bench (bugrelayport=, coopbug::RelayPlainOk) */
    const int secure = uc.nScheme == INTERNET_SCHEME_HTTPS ? 1 : 0;
    std::string hostA;   /* the host name in ASCII (anything else becomes '?', never the loopback name) */
    for (size_t i = 0; i < host.size(); ++i) hostA += (host[i] > 0 && host[i] < 128) ? (char)host[i] : '?';
    if (secure == 0 && coopbug::RelayPlainOk(uc.nScheme == INTERNET_SCHEME_HTTP ? 1 : 0, hostA) == 0)
    { o->relayErr = coopbug::kErrBadRelay; return 0; }
    std::wstring path = uc.lpszUrlPath ? std::wstring(uc.lpszUrlPath, uc.dwUrlPathLength) : std::wstring();
    if (uc.lpszExtraInfo) path += std::wstring(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    if (path.empty()) path = L"/";
    int winErr = 0, status = 0, stopped = 0;
    DWORD secureFlags = 0;   /* OnSecureFailure's flags: why a secure connection was refused (12175) */
    HINTERNET s = ::WinHttpOpen(swnames::kBugReportAgentW, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    HINTERNET c = 0, r = 0;
    if (s == 0) winErr = (int)::GetLastError();
    if (s != 0)
    {
        DWORD protos = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
        ::WinHttpSetOption(s, WINHTTP_OPTION_SECURE_PROTOCOLS, &protos, sizeof(protos));   /* refused on a Windows without TLS 1.2: its default stays */
        ::WinHttpSetTimeouts(s, 15000, 15000, 30000, 30000);
        c = ::WinHttpConnect(s, host.c_str(), uc.nPort, 0);   /* names the server only: nothing goes out until the request is sent */
        if (c == 0) winErr = (int)::GetLastError();
    }
    if (c != 0)
    {
        r = ::WinHttpOpenRequest(c, L"POST", path.c_str(), NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                 secure != 0 ? WINHTTP_FLAG_SECURE : 0);   /* 0: the local test service only (above) */
        if (r == 0) winErr = (int)::GetLastError();
        else if (cancel != 0 && !cancel->Hold(r)) { ::WinHttpCloseHandle(r); r = 0; stopped = 1; }   /* cancelled before the request went out */
    }
    if (r != 0)
    {
        const std::wstring head = L"Content-Type: multipart/form-data; boundary=" + Widen(boundary);
        step = coopbug::kStepReach; tStep = ::GetTickCount();
        ::WinHttpSetStatusCallback(r, OnSecureFailure, WINHTTP_CALLBACK_FLAG_SECURE_FAILURE, 0);
        if (!::WinHttpSendRequest(r, head.c_str(), (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, (DWORD)body.size(), (DWORD_PTR)&secureFlags))
            winErr = (int)::GetLastError();
        if (winErr == 0) { step = coopbug::kStepUpload; tStep = ::GetTickCount(); }
        while (winErr == 0 && sent < body.size())
        {
            if (*stop != 0) { stopped = 1; break; }
            const DWORD chunk = (DWORD)((body.size() - sent) > 65536u ? 65536u : (body.size() - sent));
            DWORD wrote = 0;
            if (!::WinHttpWriteData(r, &body[sent], chunk, &wrote)) { winErr = (int)::GetLastError(); break; }
            sent += wrote;
            if (progress != 0) progress(progressCtx, (int)((unsigned long long)sent * 100ull / (unsigned long long)body.size()));
        }
        if (winErr == 0 && !stopped) { step = coopbug::kStepAnswer; tStep = ::GetTickCount(); }
        if (winErr == 0 && !stopped && !::WinHttpReceiveResponse(r, NULL)) winErr = (int)::GetLastError();
        if (winErr == 0 && !stopped)
        {
            step = coopbug::kStepRead; tStep = ::GetTickCount();
            DWORD st = 0, sz = sizeof(st);
            if (::WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &st, &sz, WINHTTP_NO_HEADER_INDEX))
                status = (int)st;
            else winErr = (int)::GetLastError();
            /* the service's Retry-After (seconds) on a 503, read as TEXT - WinHTTP refuses WINHTTP_QUERY_FLAG_NUMBER
               for this header (error 12154; run T2569 waited the 5 s default although the service sent 3) */
            wchar_t raBuf[64]; DWORD raSz = sizeof(raBuf);
            if (winErr == 0 && ::WinHttpQueryHeaders(r, WINHTTP_QUERY_RETRY_AFTER, WINHTTP_HEADER_NAME_BY_INDEX, raBuf, &raSz, WINHTTP_NO_HEADER_INDEX))
            {
                std::string raText;
                for (DWORD i = 0; i < raSz / sizeof(wchar_t) && i < 63; ++i) raText += (raBuf[i] > 0 && raBuf[i] < 128) ? (char)raBuf[i] : (char)63;
                o->retryAfterSec = coopbug::RetryAfterSeconds(raText);
            }
            char buf[4096];
            DWORD avail = 0, total = 0;
            while (winErr == 0 && total < 65536 && ::WinHttpQueryDataAvailable(r, &avail) && avail != 0)
            {
                DWORD n = 0;
                if (!::WinHttpReadData(r, buf, avail > sizeof(buf) ? (DWORD)sizeof(buf) : avail, &n) || n == 0) break;
                if (o->reply.size() < 4096) o->reply.append(buf, (o->reply.size() + n) > 4096 ? 4096 - o->reply.size() : n);   /* the answer's text is kept */
                total += n;
            }
        }
    }
    if (r != 0 && (cancel == 0 || cancel->Release())) ::WinHttpCloseHandle(r);   /* a cancel that took the handle closes it */
    if (c != 0) ::WinHttpCloseHandle(c);
    if (s != 0) ::WinHttpCloseHandle(s);
    const DWORD tEnd = ::GetTickCount();
    *trace = coopbug::SendTraceText(step, (unsigned long)(tEnd - t0), (unsigned long)(tEnd - tStep), (unsigned long)sent, (unsigned long)body.size());
    if (winErr == ERROR_WINHTTP_SECURE_FAILURE) *trace += "; " + coopbug::SecureFailureText((unsigned long)secureFlags);
    o->winErr = winErr; o->status = status;
    if (stopped || (cancel != 0 && *stop != 0 && !coopbug::SendSucceeded(winErr, status))) return -1;
    return coopbug::SendSucceeded(winErr, status) ? 1 : 0;
}

}   /* namespace reportsend */

#endif
