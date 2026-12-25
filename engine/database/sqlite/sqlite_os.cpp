#include "database/sqlite/sqlite_os.h"
#include "database/sqlite/sqlite_vfs.h"

#include <sqlite3.h>

#include "sync/atomic.h"

// The library's start-up. Mutexes, files and locks are SQLite's own (third_party/sqlite/VENDORED.md).

namespace vse::database::sqlite_detail
{

namespace
{
Atomic<unsigned long long> g_prepared_statements{0};
}  // namespace

void NotePreparedStatement()
{
    g_prepared_statements.FetchAdd(1, MemoryOrder::Relaxed);
}

unsigned long long PreparedStatementCount()
{
    return g_prepared_statements.Load(MemoryOrder::Relaxed);
}

int InitializeSqlite()
{
    static const int result = []
    {
        const int rc = sqlite3_initialize();
        return rc != SQLITE_OK ? rc : RegisterEngineVfs();
    }();
    return result;
}

}  // namespace vse::database::sqlite_detail
