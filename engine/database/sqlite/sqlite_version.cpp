#include "database/sqlite/sqlite_version.h"

#include <sqlite3.h>

#include "database/sqlite/sqlite_os.h"

namespace vse::database
{

const char* SqliteVersion()
{
    // The version needs no initialization; asking for it starts SQLite, so a failure to start shows here.
    if (sqlite_detail::InitializeSqlite() != SQLITE_OK)
    {
        return nullptr;
    }
    return sqlite3_libversion();
}

}  // namespace vse::database
