#include "save_file.h"

#include "database/sqlite/sqlite_database.h"
#include "io/file_system.h"
#include "io/path.h"
#include "jobs/job.h"
#include "storage/sql_store.h"
#include "sync/thread.h"

namespace game
{

namespace
{

constexpr storage::EntityKey kRecord{0, 1};

bool OpenStore(StringView path, database::OpenMode mode, UniquePtr<database::Connection>* connection,
               UniquePtr<storage::SqlStore>* store)
{
    database::SqliteDatabase sqlite;
    database::OpenOptions options;
    options.location = path;
    options.mode = mode;
    // A rollback journal, so that what was committed is in the one file that is renamed, and not in a log beside it.
    options.journal_mode = database::JournalMode::Delete;
    return sqlite.Open(options, connection).Ok() && storage::SqlStore::Open(**connection, store).Ok();
}

}  // namespace

bool WriteSaveFile(StringView path, ByteSpan data)
{
    io::Path target;
    io::Path partial;
    String<HeapAllocator> name(HeapAllocator::Default(), path);
    name.Append(StringView(".part"));
    if (!io::Path::Parse(path, io::NativePathStyle(), &target) ||
        !io::Path::Parse(name.View(), io::NativePathStyle(), &partial) ||
        (!target.Parent().IsEmpty() && !io::CreateDirectories(target.Parent()).Ok()))
    {
        return false;
    }
    static_cast<void>(io::Remove(partial));  // what a write that was cut off left
    bool written = false;
    {
        UniquePtr<database::Connection> connection;
        UniquePtr<storage::SqlStore> store;
        written = OpenStore(name.View(), database::OpenMode::Create, &connection, &store) &&
                  store->Put(storage::EntityRecord::Make(kRecord, data)).Ok();
    }
    return written && io::Rename(partial, target).Ok();
}

bool ReadSaveFile(StringView path, Vector<byte>* data)
{
    io::Path file;
    if (!io::Path::Parse(path, io::NativePathStyle(), &file) || !io::Exists(file))
    {
        return false;
    }
    UniquePtr<database::Connection> connection;
    UniquePtr<storage::SqlStore> store;
    storage::EntityRecord record;
    if (!OpenStore(path, database::OpenMode::ReadWrite, &connection, &store) || !store->Get(kRecord, &record).Ok() ||
        !record.HashMatches())
    {
        return false;
    }
    *data = Move(record.blob);
    return true;
}

struct SaveWriter::Task
{
    Task(jobs::Scheduler& s, StringView p, Vector<byte> d)
        : scheduler(s), path(HeapAllocator::Default(), p), data(Move(d)), counter(s)
    {
    }
    jobs::Scheduler& scheduler;
    String<HeapAllocator> path;
    Vector<byte> data;
    bool written = false;
    jobs::Counter counter;
};

namespace
{

jobs::Job Write(SaveWriter::Task* task)
{
    task->written = WriteSaveFile(task->path.View(), ByteSpan(task->data.Data(), task->data.Size()));
    co_return;
}

}  // namespace

SaveWriter::SaveWriter() = default;

SaveWriter::~SaveWriter()
{
    Wait();
}

bool SaveWriter::Start(jobs::Scheduler& scheduler, StringView path, Vector<byte> data)
{
    if (Busy())
    {
        return false;
    }
    task_ = MakeUnique<Task>(scheduler, path, Move(data));
    jobs::Spawn(task_->counter, Write(task_.Get()));
    if (scheduler.ParticipantCount() == 1)
    {
        scheduler.HelpUntil(task_->counter);  // nobody else would run it
    }
    return true;
}

bool SaveWriter::Busy() const
{
    return task_.Get() != nullptr && !task_->counter.IsZero();
}

bool SaveWriter::Poll(bool* written)
{
    if (task_.Get() == nullptr || Busy())
    {
        return false;
    }
    *written = task_->written;
    task_.Reset();
    return true;
}

void SaveWriter::Wait()
{
    if (task_.Get() == nullptr)
    {
        return;
    }
    while (!task_->counter.IsZero())
    {
        ThisThread::Yield();
    }
}

}  // namespace game
