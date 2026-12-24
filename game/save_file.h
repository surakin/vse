#pragma once
// The one saved game: what `GameWorld::Save` wrote, in a database file of the user's, written without holding a frame
// up.
#include "containers/unique_ptr.h"
#include "containers/vector.h"
#include "jobs/counter.h"
#include "jobs/scheduler.h"
#include "string/string.h"
#include "types.h"

namespace game
{

using namespace vse;

// Replaces the file at `path`, whole or not at all: a failed write leaves what was there.
bool WriteSaveFile(StringView path, ByteSpan data);
// False for a file that is not there, is not a save or is damaged.
bool ReadSaveFile(StringView path, Vector<byte>* data);

// `WriteSaveFile` as a job: one write at a time.
class SaveWriter
{
public:
    SaveWriter();
    ~SaveWriter();
    SaveWriter(const SaveWriter&) = delete;
    SaveWriter& operator=(const SaveWriter&) = delete;

    // False, doing nothing, while the last one is under way.
    bool Start(jobs::Scheduler& scheduler, StringView path, Vector<byte> data);
    bool Busy() const;
    // Once, when a started write has ended: true, with whether it was written.
    bool Poll(bool* written);
    // Until the write under way has ended.
    void Wait();

    struct Task;

private:
    UniquePtr<Task> task_;
};

}  // namespace game
