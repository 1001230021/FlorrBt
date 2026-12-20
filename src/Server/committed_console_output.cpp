#include "committed_console_output.h"
#include "Persistence/account_store.h"
#include "../Engine/logger.h"
#include <deque>
#include <utility>

namespace
{
struct SOutput { std::string message; std::uint64_t generation; };
std::deque<SOutput> outputs;
}

bool QueueCommittedConsoleOutput(std::string message, std::uint64_t save_generation)
{
    if (outputs.size() >= 128 || message.size() > 8192) return false;
    outputs.push_back({std::move(message), save_generation});
    return true;
}

void PublishCommittedConsoleOutput()
{
    for (auto it = outputs.begin(); it != outputs.end();)
        if (CAccountDataStore::IsSaveCommitted(it->generation))
        {
            LOG_INFO("invitation", it->message);
            it = outputs.erase(it);
        }
        else ++it;
}
