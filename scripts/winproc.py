"""Windows process-token and Job Object helpers for the Windows queue backend.

Only the Windows code paths in scripts/gq.py and the Windows runners use this
module.  A process token is its creation time: unlike a PID it cannot be reused
while the process is alive, so cancellation and crash recovery never touch an
unrelated process that happens to have the same PID.
"""

from __future__ import annotations

import contextlib
import ctypes
import os
import subprocess
from ctypes import wintypes
from typing import Self

PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
PROCESS_TERMINATE = 0x0001
PROCESS_SET_QUOTA = 0x0100
SYNCHRONIZE = 0x00100000
STILL_ACTIVE = 259
ERROR_ACCESS_DENIED = 5
SystemProcessInformation = 5
STATUS_INFO_LENGTH_MISMATCH = 0xC0000004
JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE = 0x2000
CREATE_SUSPENDED = 0x00000004
JobObjectBasicAccountingInformation = 1
JobObjectExtendedLimitInformation = 9

_create_job = None
if os.name == "nt":
    _ntdll = ctypes.WinDLL("ntdll")
    _ntdll.NtResumeProcess.argtypes = [wintypes.HANDLE]
    _ntdll.NtResumeProcess.restype = ctypes.c_long
    _ntdll.NtQuerySystemInformation.argtypes = [
        ctypes.c_int, ctypes.c_void_p, wintypes.ULONG, ctypes.POINTER(wintypes.ULONG)]
    _ntdll.NtQuerySystemInformation.restype = ctypes.c_long
    _k32 = ctypes.WinDLL("kernel32", use_last_error=True)
    _k32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
    _k32.OpenProcess.restype = wintypes.HANDLE
    _k32.CloseHandle.argtypes = [wintypes.HANDLE]
    _k32.CloseHandle.restype = wintypes.BOOL
    _k32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
    _k32.GetExitCodeProcess.restype = wintypes.BOOL
    _k32.GetProcessTimes.argtypes = [
        wintypes.HANDLE,
        ctypes.POINTER(wintypes.FILETIME),
        ctypes.POINTER(wintypes.FILETIME),
        ctypes.POINTER(wintypes.FILETIME),
        ctypes.POINTER(wintypes.FILETIME),
    ]
    _k32.GetProcessTimes.restype = wintypes.BOOL
    _k32.TerminateProcess.argtypes = [wintypes.HANDLE, wintypes.UINT]
    _k32.TerminateProcess.restype = wintypes.BOOL
    _k32.CreateJobObjectW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR]
    _k32.CreateJobObjectW.restype = wintypes.HANDLE
    _k32.SetInformationJobObject.argtypes = [wintypes.HANDLE, ctypes.c_int, ctypes.c_void_p, wintypes.DWORD]
    _k32.SetInformationJobObject.restype = wintypes.BOOL
    _k32.AssignProcessToJobObject.argtypes = [wintypes.HANDLE, wintypes.HANDLE]
    _k32.AssignProcessToJobObject.restype = wintypes.BOOL
    _k32.TerminateJobObject.argtypes = [wintypes.HANDLE, wintypes.UINT]
    _k32.TerminateJobObject.restype = wintypes.BOOL
    _k32.QueryInformationJobObject.argtypes = [
        wintypes.HANDLE,
        ctypes.c_int,
        ctypes.c_void_p,
        wintypes.DWORD,
        ctypes.POINTER(wintypes.DWORD),
    ]
    _k32.QueryInformationJobObject.restype = wintypes.BOOL


class _IO_COUNTERS(ctypes.Structure):
    _fields_ = [
        ("ReadOperationCount", ctypes.c_ulonglong),
        ("WriteOperationCount", ctypes.c_ulonglong),
        ("OtherOperationCount", ctypes.c_ulonglong),
        ("ReadTransferCount", ctypes.c_ulonglong),
        ("WriteTransferCount", ctypes.c_ulonglong),
        ("OtherTransferCount", ctypes.c_ulonglong),
    ]


class _JOBOBJECT_BASIC_LIMIT_INFORMATION(ctypes.Structure):
    _fields_ = [
        ("PerProcessUserTimeLimit", ctypes.c_longlong),
        ("PerJobUserTimeLimit", ctypes.c_longlong),
        ("LimitFlags", wintypes.DWORD),
        ("MinimumWorkingSetSize", ctypes.c_size_t),
        ("MaximumWorkingSetSize", ctypes.c_size_t),
        ("ActiveProcessLimit", wintypes.DWORD),
        ("Affinity", ctypes.c_size_t),
        ("PriorityClass", wintypes.DWORD),
        ("SchedulingClass", wintypes.DWORD),
    ]


class _JOBOBJECT_EXTENDED_LIMIT_INFORMATION(ctypes.Structure):
    _fields_ = [
        ("BasicLimitInformation", _JOBOBJECT_BASIC_LIMIT_INFORMATION),
        ("IoInfo", _IO_COUNTERS),
        ("ProcessMemoryLimit", ctypes.c_size_t),
        ("JobMemoryLimit", ctypes.c_size_t),
        ("PeakProcessMemoryUsed", ctypes.c_size_t),
        ("PeakJobMemoryUsed", ctypes.c_size_t),
    ]


class _JOBOBJECT_BASIC_ACCOUNTING_INFORMATION(ctypes.Structure):
    _fields_ = [
        ("TotalUserTime", ctypes.c_longlong),
        ("TotalKernelTime", ctypes.c_longlong),
        ("ThisPeriodTotalUserTime", ctypes.c_longlong),
        ("ThisPeriodTotalKernelTime", ctypes.c_longlong),
        ("TotalPageFaultCount", wintypes.DWORD),
        ("TotalProcesses", wintypes.DWORD),
        ("ActiveProcesses", wintypes.DWORD),
        ("TotalTerminatedProcesses", wintypes.DWORD),
    ]


class _SYSTEM_PROCESS_INFORMATION(ctypes.Structure):
    """The head of a record; the threads and the image name follow it."""

    _fields_ = [
        ("NextEntryOffset", wintypes.ULONG),
        ("NumberOfThreads", wintypes.ULONG),
        ("Reserved", ctypes.c_byte * 24),
        ("CreateTime", ctypes.c_longlong),
        ("UserTime", ctypes.c_longlong),
        ("KernelTime", ctypes.c_longlong),
        ("ImageNameLength", wintypes.USHORT),
        ("ImageNameMaximumLength", wintypes.USHORT),
        ("ImageNameBuffer", ctypes.c_void_p),
        ("BasePriority", wintypes.LONG),
        ("UniqueProcessId", ctypes.c_void_p),
    ]


def stdin_eof(stream) -> bool:
    """Nonblocking Windows check whether an inherited pipe/disk stdin reached EOF."""
    if os.name != "nt":
        return False
    import msvcrt
    try:
        fd = stream.fileno()
        handle = msvcrt.get_osfhandle(fd)
    except (AttributeError, OSError, ValueError):
        return False
    k32 = _k32
    k32.GetFileType.argtypes = [wintypes.HANDLE]
    k32.GetFileType.restype = wintypes.DWORD
    k32.PeekNamedPipe.argtypes = [
        wintypes.HANDLE, ctypes.c_void_p, wintypes.DWORD, ctypes.c_void_p,
        ctypes.POINTER(wintypes.DWORD), ctypes.c_void_p,
    ]
    k32.PeekNamedPipe.restype = wintypes.BOOL
    k32.GetConsoleMode.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
    k32.GetConsoleMode.restype = wintypes.BOOL
    k32.GetFileSizeEx.argtypes = [wintypes.HANDLE, ctypes.POINTER(ctypes.c_longlong)]
    k32.GetFileSizeEx.restype = wintypes.BOOL
    file_type = int(k32.GetFileType(wintypes.HANDLE(handle)))
    if file_type == 3:  # FILE_TYPE_PIPE
        available = wintypes.DWORD(0)
        if k32.PeekNamedPipe(wintypes.HANDLE(handle), None, 0, None, ctypes.byref(available), None):
            return False
        return ctypes.get_last_error() in (109, 232)  # ERROR_BROKEN_PIPE / ERROR_NO_DATA
    if file_type == 2:  # FILE_TYPE_CHAR
        mode = wintypes.DWORD(0)
        # NUL or another non-console character device is already at EOF;
        # a real console stays open.
        return not k32.GetConsoleMode(wintypes.HANDLE(handle), ctypes.byref(mode))
    if file_type == 1:  # FILE_TYPE_DISK
        size = ctypes.c_longlong(0)
        if k32.GetFileSizeEx(wintypes.HANDLE(handle), ctypes.byref(size)):
            try:
                return os.lseek(fd, 0, os.SEEK_CUR) >= size.value
            except OSError:
                return False
    return False


def _require_windows() -> None:
    if os.name != "nt":
        raise OSError("winproc is only available on Windows")


def spawn_suspended(command, **kwargs):
    """Start a process with its primary thread suspended.

    No user code runs until resume_process(handle) succeeds.  The caller can
    assign the process to a Job Object first, closing the create-before-assign
    race.  On any failure in spawn_in_job the suspended process is killed.
    """
    _require_windows()
    flags = int(kwargs.pop("creationflags", 0)) | CREATE_SUSPENDED
    return subprocess.Popen([str(part) for part in command],
                            creationflags=flags, **kwargs)


def resume_process(process_handle) -> None:
    _require_windows()
    handle = wintypes.HANDLE(int(process_handle))
    status = int(_ntdll.NtResumeProcess(handle))
    if status != 0:
        raise OSError(f"NtResumeProcess failed: 0x{status & 0xFFFFFFFF:08x}")


def spawn_in_job(job, command, **kwargs):
    """Spawn a process suspended, assign it to job, then resume it.

    If assignment or resumption fails, the process is killed and reaped before
    the exception propagates; no process is left behind and no user code ran.
    """
    _require_windows()
    proc = spawn_suspended(command, **kwargs)
    try:
        job.assign(proc._handle)
        resume_process(proc._handle)
    except BaseException:
        with contextlib.suppress(Exception):
            proc.kill()
        with contextlib.suppress(Exception):
            proc.wait(timeout=5)
        raise
    return proc


def _win_error(message: str) -> OSError:
    return OSError(ctypes.get_last_error(), message)


def _token_for_handle(handle) -> str | None:
    creation = wintypes.FILETIME()
    exit_time = wintypes.FILETIME()
    kernel = wintypes.FILETIME()
    user = wintypes.FILETIME()
    if not _k32.GetProcessTimes(
        handle,
        ctypes.byref(creation),
        ctypes.byref(exit_time),
        ctypes.byref(kernel),
        ctypes.byref(user),
    ):
        return None
    return f"{creation.dwHighDateTime:08x}{creation.dwLowDateTime:08x}"


def _listed_creation_token(pid: int) -> str | None:
    """The token from the system's process list, which needs no access to the process."""
    size = 1 << 20
    while True:
        buffer = ctypes.create_string_buffer(size)
        needed = wintypes.ULONG()
        status = _ntdll.NtQuerySystemInformation(SystemProcessInformation, buffer, size,
                                                 ctypes.byref(needed)) & 0xFFFFFFFF
        if status != STATUS_INFO_LENGTH_MISMATCH:
            break
        size = max(size * 2, needed.value + (1 << 16))  # processes start between the calls
    if status:
        raise OSError(f"NtQuerySystemInformation failed: 0x{status:08x}")
    offset = 0
    while True:
        record = _SYSTEM_PROCESS_INFORMATION.from_buffer(buffer, offset)
        if (record.UniqueProcessId or 0) == pid:
            # an exited process stays listed without threads while somebody holds its handle
            return f"{record.CreateTime:016x}" if record.NumberOfThreads else None
        if not record.NextEntryOffset:
            return None
        offset += record.NextEntryOffset


def process_creation_token(pid: int) -> str | None:
    """Return a stable creation token for a live process, or None if absent/exited.

    A client on the desktop runs without the administrators' rights and may not open
    the processes of an SSH session.  Refused access does not mean that a process is gone.
    """
    _require_windows()
    handle = _k32.OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, False, int(pid))
    if not handle:
        if ctypes.get_last_error() == ERROR_ACCESS_DENIED:
            return _listed_creation_token(int(pid))
        return None
    try:
        code = wintypes.DWORD()
        if _k32.GetExitCodeProcess(handle, ctypes.byref(code)) and code.value != STILL_ACTIVE:
            return None
        return _token_for_handle(handle)
    finally:
        _k32.CloseHandle(handle)


def process_alive(pid: int | None, token: str | None) -> bool:
    """True only for a live process with the exact creation token we recorded."""
    if os.name != "nt" or not pid or not token:
        return False
    return process_creation_token(pid) == str(token)


def terminate_process(pid: int | None, token: str | None, exit_code: int = 1) -> bool:
    """Terminate pid only if it is alive and still has the recorded token."""
    if os.name != "nt" or not pid or not token:
        return False
    _require_windows()
    handle = _k32.OpenProcess(
        PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | SYNCHRONIZE,
        False,
        int(pid),
    )
    if not handle:
        return False
    try:
        code = wintypes.DWORD()
        if not _k32.GetExitCodeProcess(handle, ctypes.byref(code)) or code.value != STILL_ACTIVE:
            return False
        if _token_for_handle(handle) != str(token):
            return False
        return bool(_k32.TerminateProcess(handle, int(exit_code)))
    finally:
        _k32.CloseHandle(handle)


class JobObject:
    """A kill-on-close Windows Job Object containing exactly one command tree."""

    def __init__(self) -> None:
        self.handle = None
        self._closed = False

    def create(self, kill_on_close: bool = True) -> JobObject:
        _require_windows()
        handle = _k32.CreateJobObjectW(None, None)
        if not handle:
            raise _win_error("CreateJobObjectW")
        self.handle = handle
        if kill_on_close:
            info = _JOBOBJECT_EXTENDED_LIMIT_INFORMATION()
            info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
            if not _k32.SetInformationJobObject(
                self.handle,
                JobObjectExtendedLimitInformation,
                ctypes.cast(ctypes.byref(info), ctypes.c_void_p),
                ctypes.sizeof(info),
            ):
                error = _win_error("SetInformationJobObject")
                self.close()
                raise error
        return self

    def assign(self, process_handle) -> None:
        _require_windows()
        if not self.handle or self._closed:
            raise OSError("job object is closed")
        handle_value = int(process_handle)
        if not _k32.AssignProcessToJobObject(self.handle, wintypes.HANDLE(handle_value)):
            raise _win_error("AssignProcessToJobObject")

    def active_processes(self) -> int | None:
        if os.name != "nt" or not self.handle or self._closed:
            return None
        info = _JOBOBJECT_BASIC_ACCOUNTING_INFORMATION()
        if not _k32.QueryInformationJobObject(
            self.handle,
            JobObjectBasicAccountingInformation,
            ctypes.cast(ctypes.byref(info), ctypes.c_void_p),
            ctypes.sizeof(info),
            None,
        ):
            return None
        return int(info.ActiveProcesses)

    def terminate(self, exit_code: int = 1) -> bool:
        if os.name != "nt" or not self.handle or self._closed:
            return False
        return bool(_k32.TerminateJobObject(self.handle, int(exit_code)))

    def close(self) -> None:
        if self.handle and not self._closed:
            _k32.CloseHandle(self.handle)
            self.handle = None
            self._closed = True

    def __enter__(self) -> Self:
        return self.create()

    def __exit__(self, *_exc) -> None:
        self.close()
