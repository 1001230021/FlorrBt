#pragma once

#include "support/server_fixture.h"

namespace runtime_test
{
class SDestructiveLeaveController : public IGameController
{
  public:
    explicit SDestructiveLeaveController(int* calls = nullptr, bool remove_now = true)
        : m_calls(calls), m_remove_now(remove_now) {}
    void OnTick(CGameWorld&, float) override {}
    std::string_view SnapshotKey() const override { return "test.destructive_leave"; }
    void OnPlayerDepartureCommitted(CGameWorld& world, CPlayer& player, CEntity* departing) override
    {
        if (m_calls) ++*m_calls;
        if (CEntity* entity = player.GetEntity())
        {
            CGameWorld* owner_world = entity->GameWorld();
            entity->MarkForDestroy();
            if (m_remove_now) owner_world->FlushEntityRemovals();
        }
    }
  private:
    int* m_calls;
    bool m_remove_now;
};

class SMutatingMembershipController : public IGameController
{
  public:
    std::function<void(CGameWorld&, CPlayer&)> on_enter;
    std::function<void(CGameWorld&, CPlayer&)> on_leave;
    std::function<bool(const SPlayerTransitionView&, EPlayerTransitionSide, std::string&)> preflight;
    void OnTick(CGameWorld&, float) override {}
    std::string_view SnapshotKey() const override { return "test.mutating_membership"; }
    bool ValidatePlayerTransition(const SPlayerTransitionView& view, EPlayerTransitionSide side, std::string& error) const override
    { return !preflight || preflight(view, side, error); }
    void OnPlayerArrivalCommitted(CGameWorld& world, CPlayer& player) override
    {
        if (on_enter) on_enter(world, player);
    }
    void OnPlayerDepartureCommitted(CGameWorld& world, CPlayer& player, CEntity* departing) override
    {
        if (on_leave) on_leave(world, player);
    }
};
} // namespace runtime_test
