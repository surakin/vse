#include "database/sqlite/sqlite_vfs.h"

#include "build_defs.h"
#include "cstr/cstr.h"
#include "cstr/mem_ops.h"
#include "database/sqlite/sqlite_os.h"
#include "sync/atomic.h"
#include "types.h"

// Files, locks and the write-ahead log's shared memory are SQLite's own (its unix and Windows file systems), so several
// processes can use one database as SQLite documents. This file only passes every call through to that file system, so
// that a test can make writes, syncs and truncations fail.

namespace vse::database::sqlite_detail
{
namespace
{

// --- fault injection (tests)
// ---------------------------------------------------------------------------------------------------------------------

Atomic<unsigned> g_fault_ops(0);
Atomic<long long> g_fault_countdown(-1);
Atomic<bool> g_fault_crash(false);
Atomic<bool> g_fault_dead(false);
Atomic<long long> g_fault_seen(0);

// True when `op` must fail now. A dead (crashed) process fails every operation, whatever its kind.
bool FaultNow(unsigned op)
{
    if (g_fault_dead.Load())
    {
        return true;
    }
    if ((g_fault_ops.Load() & op) == 0)
    {
        return false;
    }
    g_fault_seen.FetchAdd(1);
    if (g_fault_countdown.FetchSub(1) != 0)
    {
        return false;
    }
    if (g_fault_crash.Load())
    {
        g_fault_dead.Store(true);
    }
    return true;
}

// --- the pass-through file
// ---------------------------------------------------------------------------------------------------------------------

// The system's file follows this header in the memory SQLite allocates.
struct PassFile
{
    sqlite3_file base;
    sqlite3_io_methods methods;  // the system file's, with the faulting calls replaced
};

sqlite3_file* Real(sqlite3_file* file)
{
    return reinterpret_cast<sqlite3_file*>(reinterpret_cast<PassFile*>(file) + 1);
}

int FileClose(sqlite3_file* f)
{
    return Real(f)->pMethods->xClose(Real(f));
}
int FileRead(sqlite3_file* f, void* buffer, int amount, sqlite3_int64 offset)
{
    return Real(f)->pMethods->xRead(Real(f), buffer, amount, offset);
}
int FileWrite(sqlite3_file* f, const void* buffer, int amount, sqlite3_int64 offset)
{
    return FaultNow(kFaultWrite) ? SQLITE_IOERR_WRITE : Real(f)->pMethods->xWrite(Real(f), buffer, amount, offset);
}
int FileTruncate(sqlite3_file* f, sqlite3_int64 size)
{
    return FaultNow(kFaultTruncate) ? SQLITE_IOERR_TRUNCATE : Real(f)->pMethods->xTruncate(Real(f), size);
}
int FileSync(sqlite3_file* f, int flags)
{
    return FaultNow(kFaultSync) ? SQLITE_IOERR_FSYNC : Real(f)->pMethods->xSync(Real(f), flags);
}
int FileSize(sqlite3_file* f, sqlite3_int64* size)
{
    return Real(f)->pMethods->xFileSize(Real(f), size);
}
int FileLock(sqlite3_file* f, int level)
{
    return Real(f)->pMethods->xLock(Real(f), level);
}
int FileUnlock(sqlite3_file* f, int level)
{
    return Real(f)->pMethods->xUnlock(Real(f), level);
}
int FileCheckReservedLock(sqlite3_file* f, int* result)
{
    return Real(f)->pMethods->xCheckReservedLock(Real(f), result);
}
int FileControl(sqlite3_file* f, int op, void* argument)
{
    return Real(f)->pMethods->xFileControl(Real(f), op, argument);
}
int FileSectorSize(sqlite3_file* f)
{
    return Real(f)->pMethods->xSectorSize(Real(f));
}
int FileDeviceCharacteristics(sqlite3_file* f)
{
    return Real(f)->pMethods->xDeviceCharacteristics(Real(f));
}
int FileShmMap(sqlite3_file* f, int page, int size, int extend, void volatile** out)
{
    return Real(f)->pMethods->xShmMap(Real(f), page, size, extend, out);
}
int FileShmLock(sqlite3_file* f, int offset, int n, int flags)
{
    return Real(f)->pMethods->xShmLock(Real(f), offset, n, flags);
}
void FileShmBarrier(sqlite3_file* f)
{
    Real(f)->pMethods->xShmBarrier(Real(f));
}
int FileShmUnmap(sqlite3_file* f, int delete_flag)
{
    return Real(f)->pMethods->xShmUnmap(Real(f), delete_flag);
}
int FileFetch(sqlite3_file* f, sqlite3_int64 offset, int amount, void** out)
{
    return Real(f)->pMethods->xFetch(Real(f), offset, amount, out);
}
int FileUnfetch(sqlite3_file* f, sqlite3_int64 offset, void* page)
{
    return Real(f)->pMethods->xUnfetch(Real(f), offset, page);
}

// --- the pass-through file system
// ---------------------------------------------------------------------------------------------------------------------

sqlite3_vfs* System(sqlite3_vfs* vfs)
{
    return static_cast<sqlite3_vfs*>(vfs->pAppData);
}

int VfsOpen(sqlite3_vfs* vfs, sqlite3_filename name, sqlite3_file* file, int flags, int* out_flags)
{
    file->pMethods = nullptr;
    // A crashed process creates nothing (FaultNow(0) asks only whether it has crashed).
    if ((flags & SQLITE_OPEN_CREATE) != 0 && FaultNow(0))
    {
        return SQLITE_CANTOPEN;
    }
    const int rc = System(vfs)->xOpen(System(vfs), name, Real(file), flags, out_flags);
    const sqlite3_io_methods* real = Real(file)->pMethods;
    if (real == nullptr)
    {
        return rc;  // nothing to close
    }
    PassFile* self = reinterpret_cast<PassFile*>(file);
    // The version of the system's file: SQLite calls only what that version has.
    self->methods = {real->iVersion,
                     FileClose,
                     FileRead,
                     FileWrite,
                     FileTruncate,
                     FileSync,
                     FileSize,
                     FileLock,
                     FileUnlock,
                     FileCheckReservedLock,
                     FileControl,
                     FileSectorSize,
                     FileDeviceCharacteristics,
                     FileShmMap,
                     FileShmLock,
                     FileShmBarrier,
                     FileShmUnmap,
                     FileFetch,
                     FileUnfetch};
    file->pMethods = &self->methods;
    return rc;  // a failed open that left a file to close still closes through us
}

int VfsDelete(sqlite3_vfs* vfs, const char* name, int sync_directory)
{
    return FaultNow(0) ? SQLITE_IOERR_DELETE : System(vfs)->xDelete(System(vfs), name, sync_directory);
}
int VfsAccess(sqlite3_vfs* vfs, const char* name, int flags, int* result)
{
    return System(vfs)->xAccess(System(vfs), name, flags, result);
}
int VfsFullPathname(sqlite3_vfs* vfs, const char* name, int capacity, char* out)
{
    const int rc = System(vfs)->xFullPathname(System(vfs), name, capacity, out);
#if ENGINE_PLATFORM_WINDOWS
    // SQLite adds no `\\?\` prefix, without which Windows refuses a long path; its journal and log names derive from
    // this one.
    constexpr usize kShortPath = 247;
    const usize length = rc == SQLITE_OK ? CStrLength(out) : 0;
    if (length > kShortPath && out[1] == ':' && static_cast<usize>(capacity) > length + 4)
    {
        MemMove(out + 4, out, length + 1);
        MemCopy(out, "\\\\?\\", 4);
    }
#endif
    return rc;
}
int VfsRandomness(sqlite3_vfs* vfs, int count, char* out)
{
    return System(vfs)->xRandomness(System(vfs), count, out);
}
int VfsSleep(sqlite3_vfs* vfs, int microseconds)
{
    return System(vfs)->xSleep(System(vfs), microseconds);
}
int VfsCurrentTime(sqlite3_vfs* vfs, double* out)
{
    return System(vfs)->xCurrentTime(System(vfs), out);
}
int VfsGetLastError(sqlite3_vfs* vfs, int size, char* out)
{
    return System(vfs)->xGetLastError(System(vfs), size, out);
}
int VfsCurrentTimeInt64(sqlite3_vfs* vfs, sqlite3_int64* out)
{
    return System(vfs)->xCurrentTimeInt64(System(vfs), out);
}

}  // namespace

int RegisterEngineVfs()
{
    static sqlite3_vfs vfs = {};
    sqlite3_vfs* system = sqlite3_vfs_find(ENGINE_PLATFORM_WINDOWS ? "win32-longpath" : nullptr);
    if (system == nullptr || system->iVersion < 2)
    {
        return SQLITE_ERROR;
    }
    vfs.iVersion = 2;  // the version without the system-call overrides
    vfs.szOsFile = static_cast<int>(sizeof(PassFile)) + system->szOsFile;
    vfs.mxPathname = system->mxPathname;
    vfs.zName = "engine";
    vfs.pAppData = system;
    vfs.xOpen = VfsOpen;
    vfs.xDelete = VfsDelete;
    vfs.xAccess = VfsAccess;
    vfs.xFullPathname = VfsFullPathname;
    vfs.xRandomness = VfsRandomness;
    vfs.xSleep = VfsSleep;
    vfs.xCurrentTime = VfsCurrentTime;
    vfs.xGetLastError = VfsGetLastError;
    vfs.xCurrentTimeInt64 = VfsCurrentTimeInt64;
    return sqlite3_vfs_register(&vfs, 0);  // not the default: the backend names it
}

void SetFileFaults(unsigned ops, long long fail_at, bool crash)
{
    g_fault_dead.Store(false);
    g_fault_seen.Store(0);
    g_fault_crash.Store(crash);
    g_fault_countdown.Store(fail_at);
    g_fault_ops.Store(ops);
}

void ClearFileFaults()
{
    g_fault_ops.Store(0);
    g_fault_dead.Store(false);
}

long long FileFaultOpsSeen()
{
    return g_fault_seen.Load();
}

}  // namespace vse::database::sqlite_detail
