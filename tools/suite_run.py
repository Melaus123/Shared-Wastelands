"""Runs the offline suite beside the rest of a build, and lets the build link only when the suite has passed.

usage: python -I tools/suite_run.py start <folder> <program> [arguments]    start the program in the background and return at once
       python -I tools/suite_run.py wait <folder>     wait for its end, print its whole output; exit 0 only when it ended with code 0
       python -I tools/suite_run.py stop <folder>     the build failed elsewhere: end the program if it still runs, print a failed run
       (<folder>/suite.out holds the output, suite.exit the exit code, suite.run which process keeps watch)

A second copy of this script (`child`) keeps watch: it runs the program and writes suite.exit when the program has ended. There is no
time limit: `wait` waits for the watching process to end and then reads suite.exit. A watching process that ended without writing it
(it was stopped, or the program could not be started) is a failure.

NOTHING STAYS BEHIND. The watching process puts itself into a Windows job that ends all its processes with it, so ending that one
process ends the program and whatever the program started. It also ends itself when the build's cmd.exe is gone.
"""
import ctypes
import os
import subprocess
import sys
import threading
import time
from ctypes import wintypes

K = ctypes.WinDLL('kernel32', use_last_error=True)
K.OpenProcess.restype = K.GetCurrentProcess.restype = K.CreateJobObjectW.restype = wintypes.HANDLE
K.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
K.CreateJobObjectW.argtypes = [wintypes.LPVOID, wintypes.LPCWSTR]
K.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, wintypes.LPVOID, wintypes.DWORD]
K.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
K.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
K.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
K.GetProcessTimes.argtypes = [wintypes.HANDLE] + [ctypes.POINTER(wintypes.FILETIME)] * 4
K.QueryFullProcessImageNameW.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.LPWSTR, ctypes.POINTER(wintypes.DWORD)]
ACCESS = 0x100000 | 0x1000 | 0x1      # wait for it, ask about it, end it
FOREVER = 0xFFFFFFFF


class Limits(ctypes.Structure):
    """JOBOBJECT_EXTENDED_LIMIT_INFORMATION"""
    _fields_ = [('times', ctypes.c_int64 * 2), ('flags', wintypes.DWORD), ('sets', ctypes.c_size_t * 2), ('active', wintypes.DWORD),
                ('affinity', ctypes.c_size_t), ('classes', wintypes.DWORD * 2), ('io', ctypes.c_uint64 * 6), ('memory', ctypes.c_size_t * 4)]


def born(h):
    """when the process started: with its number this names one process for good, a number alone is given out again"""
    t = [wintypes.FILETIME() for _ in range(4)]
    if not K.GetProcessTimes(h, *[ctypes.byref(x) for x in t]):
        return 0
    return t[0].dwHighDateTime << 32 | t[0].dwLowDateTime


def opened(pid, when):
    """a handle of that very process, or None when it is gone"""
    h = K.OpenProcess(ACCESS, False, pid)
    return h if h and born(h) == when else None


def path(folder, end):
    return os.path.join(folder, 'suite.' + end)


def read(folder, end):
    try:
        with open(path(folder, end), 'rb') as f:
            return f.read()
    except OSError:
        return b''


def watcher(folder):
    s = read(folder, 'run').split()
    return opened(int(s[0]), int(s[1])) if len(s) == 2 else None


def end_run(folder):
    """True = it was still running and has been ended"""
    h = watcher(folder)
    if not h or K.WaitForSingleObject(h, 0) == 0:
        return False
    K.TerminateProcess(h, 1)
    K.WaitForSingleObject(h, FOREVER)
    return True


def builder():
    """number and start of the cmd.exe that runs the build file; 0 0 when something else called this script"""
    h = K.OpenProcess(ACCESS, False, os.getppid())
    name, n = ctypes.create_unicode_buffer(1024), wintypes.DWORD(1024)
    if h and K.QueryFullProcessImageNameW(h, 0, name, ctypes.byref(n)) and os.path.basename(name.value).lower() == 'cmd.exe':
        return [os.getppid(), born(h)]
    return [0, 0]


def start(folder, command):
    os.makedirs(folder, exist_ok=True)
    end_run(folder)                              # one that an earlier build in this folder left
    for x in ('exit', 'out', 'run'):
        if os.path.exists(path(folder, x)):
            os.remove(path(folder, x))
    # own files for all three streams: the build's output pipe must not stay open in the background
    p = subprocess.Popen([sys.executable, '-I', os.path.abspath(__file__), 'child', os.path.abspath(folder)] + [str(x) for x in builder()] + command,
                         stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, creationflags=subprocess.CREATE_NO_WINDOW)
    with open(path(folder, 'run'), 'w') as f:
        f.write('%d %d\n' % (p.pid, born(int(p._handle))))
    return 0


def child(folder, pid, when, command):
    job, limits = K.CreateJobObjectW(None, None), Limits()
    limits.flags = 0x2000                        # end every process of the job when its last handle closes: when this process ends
    if not (job and K.SetInformationJobObject(job, 9, ctypes.byref(limits), ctypes.sizeof(limits)) and K.AssignProcessToJobObject(job, K.GetCurrentProcess())):
        return 1
    if pid:
        def follow():
            h = opened(pid, when)
            if h:
                K.WaitForSingleObject(h, FOREVER)
            os._exit(1)
        threading.Thread(target=follow, daemon=True).start()
    t = time.time()
    with open(path(folder, 'out'), 'wb', buffering=0) as f:
        try:
            code = subprocess.call(command, cwd=os.path.dirname(os.path.abspath(command[0])), stdin=subprocess.DEVNULL, stdout=f, stderr=f)
        except OSError as e:
            f.write(('offline suite: not started: %s\r\n' % e).encode('ascii', 'replace'))
            return 1
    with open(path(folder, 'exit.new'), 'w') as f:
        f.write('%d %d\n' % (code - (1 << 32) if code >> 31 else code, time.time() - t))      # a crash as cmd.exe shows it: negative
    os.replace(path(folder, 'exit.new'), path(folder, 'exit'))
    return 0


def result(folder):
    """(passed, what to say after the output)"""
    s = read(folder, 'exit').split()
    if len(s) != 2:
        return False, 'BUILD FAILED (tests: the run ended without an exit code - the DLL was NOT relinked)'
    if s[0] != b'0':
        return False, 'BUILD FAILED (tests: a test FAILED or the runner crashed, exit %s - the DLL was NOT relinked)' % s[0].decode()
    return True, 'offline suite: ran %s s beside the build, exit 0' % s[1].decode()


def show(folder, say):
    out = read(folder, 'out')
    sys.stdout.flush()
    sys.stdout.buffer.write(out + (b'' if out.endswith(b'\n') or not out else b'\r\n'))
    sys.stdout.buffer.flush()
    print(say, flush=True)


def wait(folder):
    h = watcher(folder)
    if h:
        K.WaitForSingleObject(h, FOREVER)
    ok, say = result(folder)
    show(folder, say)
    return 0 if ok else 1


def stop(folder):
    if end_run(folder) and not read(folder, 'exit'):
        print('offline suite: stopped, the build ended before it did')
        return 0
    ok, say = result(folder)
    if ok:
        print(say)
    else:
        show(folder, say)
    return 0


def main(a):
    if len(a) >= 3 and a[0] == 'start':
        return start(a[1], a[2:])
    if len(a) >= 5 and a[0] == 'child':
        return child(a[1], int(a[2]), int(a[3]), a[4:])
    if len(a) == 2 and a[0] in ('wait', 'stop'):
        return {'wait': wait, 'stop': stop}[a[0]](a[1])
    print(__doc__)
    return 2


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
