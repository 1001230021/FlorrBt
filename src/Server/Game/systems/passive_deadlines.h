#pragma once
#include "frame_time.h"
#include <functional>
#include <map>
#include <utility>
#include <vector>

// Passive work is explicitly deadline-driven. It must not advance physics/AI
// using elapsed wall time. Owners persist UTC deadlines and rebuild tasks after
// restore; process-local steady deadlines are never serialized.
class CPassiveDeadlines
{
  public:
    using TId = std::uint64_t;
    using TCallback = std::function<void(const SFrameTime&)>;
    static constexpr std::size_t capacity = 1024;
    TId Schedule(SSteadyDeadline deadline, TCallback callback)
    {
        if (!deadline.armed) return 0;
        return Add({deadline, {}, false, std::move(callback)});
    }
    TId Schedule(SUtcDeadline deadline, TCallback callback)
    {
        if (deadline.unix_ms <= 0) return 0;
        return Add({{}, deadline, true, std::move(callback)});
    }
    bool Cancel(TId id) { return m_tasks.erase(id) != 0; }
    std::size_t Size() const { return m_tasks.size(); }
    void Clear() { m_tasks.clear(); }
    void Advance(const SFrameTime& frame)
    {
        if (!frame.valid || m_dispatching) return;
        struct SGuard { bool& active; SGuard(bool& value) : active(value) { active = true; } ~SGuard() { active = false; } } guard(m_dispatching);
        std::vector<TId> due;
        for (const auto& [id, task] : m_tasks)
            if (task.utc ? task.calendar.IsDue(frame.utc_now) : task.steady.IsDue(frame.steady_now)) due.push_back(id);
        // Remove before invoking. Callbacks can cancel peers; newly scheduled
        // immediate tasks wait until the next frame, avoiding unbounded dispatch.
        for (TId id : due)
        {
            auto found = m_tasks.find(id);
            if (found == m_tasks.end()) continue;
            auto callback = std::move(found->second.callback);
            m_tasks.erase(found);
            callback(frame);
        }
    }
  private:
    struct STask { SSteadyDeadline steady; SUtcDeadline calendar; bool utc; TCallback callback; };
    TId Add(STask task)
    {
        if (!task.callback || m_tasks.size() >= capacity || m_next_id == UINT64_MAX) return 0;
        const TId id = ++m_next_id;
        m_tasks.emplace(id, std::move(task));
        return id;
    }
    std::map<TId, STask> m_tasks;
    TId m_next_id = 0;
    bool m_dispatching = false;
};
