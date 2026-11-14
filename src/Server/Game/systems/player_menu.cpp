#include "player_lifecycle_service.h"
#include "../player.h"
#include "../gameworld.h"
#include "../gamecontext.h"
#include "../entities/flower.h"
#include "../../Persistence/account_store.h"
#include <exception>

bool CPlayer::RestoreStartMenuState(bool menu, SWorldHandle world, bool after_death)
{
    if ((menu && GetEntity()) || (!menu && (world.generation || after_death)) || world.generation == UINT64_MAX) return false;
    m_in_start_menu = menu;
    m_menu_resume_world = world;
    m_menu_resume_after_death = after_death;
    if (menu) m_needs_respawn = false;
    return true;
}

void CPlayer::ClearMenuResume()
{
    m_menu_resume_world = {};
    m_menu_resume_after_death = false;
    m_cp_stack.clear();
}

bool CPlayerLifecycleService::ReturnToStartMenu(CPlayer& player, std::string& error) const
{
    if (!player.IsAuthenticated()) { error = "Login before returning to the menu"; return false; }
    if (player.IsInStartMenu() && !player.GetEntity()) return true;
    CGameWorld* world = player.GetWorld();
    if (player.IsTransitionActive() || CAccountDataStore::IsEconomyOperationActive() ||
        (world && (world->IsTicking() || world->IsTransitionActive() || world->IsCombatEventActive() || world->IsRecovering())))
    { error = "The current scene is busy; try again"; return false; }
    if (!world) return player.RestoreStartMenuState(true, {}, false);

    const SWorldHandle resume{world->GetId(), world->GetInstanceGeneration()};
    const auto checkpoints = player.m_cp_stack;
    CEntity* entity = player.GetEntity();
    const auto actor = entity ? entity->GetHandle() : SEntityHandle{};
    const bool after_death = !entity || entity->IsDead();
    std::unique_ptr<IController> autonomous;
    try {
        if (auto* mob = dynamic_cast<CMobBase*>(entity); mob && !dynamic_cast<CPlayerFlower*>(mob) && !mob->IsMarkedForDes() && !mob->IsDead())
            if (const auto* prototype = FindMobPrototype(mob->GetMobType()); prototype && prototype->m_controller_factory)
                autonomous = prototype->m_controller_factory(mob->GetRarity());
    } catch (const std::exception& exception) { error = exception.what(); return false; }

    struct Guard {
        bool& player; bool& world;
        Guard(bool& p, bool& w):player(p),world(w){player=world=true;}
        ~Guard(){player=world=false;}
    } guard(player.m_transition_active, world->m_transition_active);
    try {
        player.ResetControlledMob();
        if (auto* controller = world->GetController()) controller->OnPlayerDepartureCommitted(*world, player, entity);
        // 回调可清理身体；随后只凭完整身份重新解析，不沿用借用指针。
        entity = world->ResolveEntity(actor);
        player.CommitOwnedEntity(nullptr);
        player.ClearNpcInventory();
        player.m_cp_stack = checkpoints;
        player.RestoreStartMenuState(true, resume, after_death);
        if (auto* flower = dynamic_cast<CPlayerFlower*>(entity)) {
            flower->MarkForDestroy(EEntityRemovalReason::Despawned);
            flower->PrepareRespawnDestroy(EEntityRemovalReason::Despawned);
        }
        else if (auto* mob = dynamic_cast<CMobBase*>(entity)) mob->ReleasePlayerControl(std::move(autonomous));
        else if (entity) entity->MarkForDestroy(EEntityRemovalReason::Despawned);
        return true;
    } catch (const std::exception& exception) {
        player.m_cp_stack = checkpoints;
        error = exception.what(); world->EnterRecovery("返回开始界面失败：" + error);
        return player.IsInStartMenu();
    }
}

bool CPlayerLifecycleService::StartFromMenu(CPlayer& player, IGameWorldResolver& worlds, std::string& error) const
{
    if (!player.IsAuthenticated() || player.GetEntity()) { error = "Login before entering the game"; return false; }
    const auto resume = player.MenuResumeWorld();
    auto* world = resume.generation ? worlds.FindWorldById(resume.id) : nullptr;
    bool valid_resume = world && world->GetInstanceGeneration() == resume.generation;
    if (!valid_resume) {
        if (resume.generation) player.ClearMenuResume();
        world = !player.IsInStartMenu() ? player.GetWorld() : nullptr;
        valid_resume = world != nullptr;
        if (!world) world = worlds.GetMainWorld();
    }
    if (player.WorldStayRemaining() > 0.f) {
        const auto stay = player.WorldStayScope();
        if (auto* restricted = worlds.FindWorldById(stay.id); restricted && restricted->GetInstanceGeneration() == stay.generation) {
            if (world != restricted) { player.m_cp_stack.clear(); valid_resume = false; }
            world = restricted;
        }
    }
    if (!world) { error = "No world is available"; return false; }
    const auto checkpoints = player.m_cp_stack;
    const bool preserve_counts = valid_resume && player.IsInStartMenu() && !player.MenuResumeAfterDeath();
    const auto reason = preserve_counts ? EPlayerSpawnReason::MenuResume
                      : valid_resume ? EPlayerSpawnReason::Respawn : EPlayerSpawnReason::Login;
    if (!SpawnPlayer(player, *world, reason)) { player.m_cp_stack=checkpoints; error="Failed to enter world"; return false; }
    // 返回菜单本身不消耗检查点次数；死亡后继续仍沿用正常重生规则。
    if (preserve_counts && player.GetWorld()==world) player.m_cp_stack=checkpoints;
    return true;
}
