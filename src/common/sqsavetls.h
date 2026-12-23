/* T-1027 D2 fold (review R2): ONE THREAD'S 'INSIDE THE ENGINE'S SQUAD SAVE' FLAG.
   The squad save 0x4FEB10, when its decision lets the save through, runs the rebuild 0x4FE980 itself; the 0x4FE980 hook must then
   pass that call straight through and count nothing, or one save is decided (and counted, and named) twice, the second time as the
   wrong road. The flag is per thread: a put-away on another thread at the same moment is still decided on its own.
   One TLS slot (TlsAlloc, not __declspec(thread): the plugin DLL is loaded after the process started - the store.cpp WriteFailTls
   pattern), made at the first use by any thread. A slot that cannot be made reads as 'not inside' (each call is then decided, as
   before this fold) and SqSaveInEngineScope::ok says so. GetLastError is kept across each use (the engine's own code runs around it).
   Shared by store.cpp and the offline suite (test_main.cpp t1027_engine_save_keep runs it on two real threads). */
#pragma once
#include <windows.h>

namespace coopown
{
inline volatile LONG* SqSaveTlsCell() { static volatile LONG s = (LONG)TLS_OUT_OF_INDEXES; return &s; }
inline DWORD SqSaveTls()
{
    volatile LONG* c = SqSaveTlsCell();
    const LONG t = *c;
    if (t != (LONG)TLS_OUT_OF_INDEXES) return (DWORD)t;
    const DWORD n = ::TlsAlloc();
    if (n == TLS_OUT_OF_INDEXES) return n;
    const LONG was = ::InterlockedCompareExchange(c, (LONG)n, (LONG)TLS_OUT_OF_INDEXES);
    if (was != (LONG)TLS_OUT_OF_INDEXES) { ::TlsFree(n); return (DWORD)was; }
    return n;
}
/* 1 = this thread is inside the engine's call that the 0x4FEB10 hook let through. ANY THREAD. */
inline int SqSaveInEngineSave()
{
    const DWORD e = ::GetLastError();
    const DWORD t = SqSaveTls();
    const int in = (t != TLS_OUT_OF_INDEXES && ::TlsGetValue(t) != 0) ? 1 : 0;
    ::SetLastError(e);
    return in;
}
/* set while the 0x4FEB10 hook runs the engine's call on this thread; the value before is put back at the end (a nested save). */
struct SqSaveInEngineScope
{
    DWORD slot; LPVOID prev; int ok;
    SqSaveInEngineScope() : slot(TLS_OUT_OF_INDEXES), prev(0), ok(0)
    {
        const DWORD e = ::GetLastError();
        slot = SqSaveTls();
        if (slot != TLS_OUT_OF_INDEXES) { prev = ::TlsGetValue(slot); ok = ::TlsSetValue(slot, (LPVOID)1) ? 1 : 0; }
        ::SetLastError(e);
    }
    ~SqSaveInEngineScope()
    {
        if (ok == 0) return;
        const DWORD e = ::GetLastError();
        ::TlsSetValue(slot, prev);
        ::SetLastError(e);
    }
private:
    SqSaveInEngineScope(const SqSaveInEngineScope&);
    SqSaveInEngineScope& operator=(const SqSaveInEngineScope&);
};
}
