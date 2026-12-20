#include "player_lifecycle_service.h"
#include "character_service.h"
#include "../player.h"
#include "../gameworld.h"
#include "../gamecontext.h"
#include "../entities/flower.h"
#include "../../Persistence/account_store.h"
#include <exception>

bool CPlayer::RestoreMenuBodyState(EWorldPlane plane, SDetachmentState state)
{
    if (!IsInStartMenu() || GetEntity() || (MenuResumeAfterDeath() && !state.HasDeferredLock()) ||
        static_cast<unsigned>(plane) > static_cast<unsigned>(EWorldPlane::Pallid) ||
        !std::isfinite(state.value) || state.value < 0.f || state.value > 1.f ||
        static_cast<unsigned>(state.phase) > static_cast<unsigned>(EDetachmentPhase::Collapsing) ||
        !std::isfinite(state.lock_remaining) || state.lock_remaining < 0.f || state.lock_remaining > 1.e9f ||
        !std::isfinite(state.deferred_delta) || std::abs(state.deferred_delta) > 1.e9 ||
        state.lock_slot < -1 || state.lock_slot > 255 ||
        (state.lock_slot < 0 && (state.deferred_delta != 0.0 || state.lock_slot_epoch != 0 || state.lock_rarity != 0)) ||
        (state.lock_slot >= 0 && (!state.lock_slot_epoch ||
         !IsKnownRarity(static_cast<ERarity>(state.lock_rarity)))))
        return false;
    m_menu_resume_plane = plane;
    m_menu_resume_detachment = state;
    return true;
}

bool CPlayer::RestoreStartMenuState(bool menu, SWorldHandle world, bool after_death)
{
    if ((menu && GetEntity()) || (!menu && (world.generation || after_death)) || world.generation == UINT64_MAX) return false;
    m_in_start_menu = menu;
    m_menu_resume_world = world;
    m_menu_resume_after_death = after_death;
    if (world.generation) m_character_resume_pending = false;
    if (menu) m_needs_respawn = false;
    return true;
}

void CPlayer::ClearMenuResume()
{
    m_menu_resume_world = {};
    m_menu_resume_after_death = false;
    m_cp_stack.clear();
    m_menu_resume_detachment.reset();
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
    const auto location = CCharacterService::CaptureLocation(player);
    const auto detachment = dynamic_cast<CPlayerFlower*>(entity) &&
                              (!after_death || entity->Detachment().HasDeferredLock())
                              ? std::optional{entity->Detachment()} : std::nullopt;
    const auto plane = entity ? entity->Plane() : EWorldPlane::Material;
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
        player.m_menu_resume_detachment = detachment;
        player.m_menu_resume_plane = plane;
        if (location) CCharacterService::SaveLocation(player, *location);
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
    std::optional<SCharacterLocation> durable_resume;
    // An existing session can still own a live room even after its body was
    // removed. That runtime affiliation takes precedence over an older public save.
    if (!valid_resume && !player.IsInStartMenu())
        if (auto* current = player.GetWorld(); current && worlds.FindWorldById(current->GetId()) == current)
        { world = current; valid_resume = true; }
    if (!valid_resume && player.m_character_resume_pending)
    {
        SCharacterLocation location;
        if (auto* saved_world = CCharacterService::ResolveLoginDestination(player, worlds, location))
        {
            world = saved_world;
            durable_resume = std::move(location);
            valid_resume = true;
        }
    }
    if (!valid_resume) {
        if (resume.generation) player.ClearMenuResume();
        world = !player.IsInStartMenu() ? player.GetWorld() : nullptr;
        valid_resume = world != nullptr;
        if (!world)
        {
            world = worlds.GetMainWorld();
            if (!world || !CCharacterService::IsPublicArea(*world) || !player.CanEnterWorld(*world))
            {
                world = nullptr;
                for (auto* candidate : worlds.GetWorlds())
                    if (candidate && CCharacterService::IsPublicArea(*candidate) && player.CanEnterWorld(*candidate) &&
                        !candidate->IsRecovering()) { world = candidate; break; }
            }
        }
    }
    if (player.WorldStayRemaining() > 0.f) {
        const auto stay = player.WorldStayScope();
        if (auto* restricted = worlds.FindWorldById(stay.id); restricted && restricted->GetInstanceGeneration() == stay.generation) {
            if (world != restricted) { player.m_cp_stack.clear(); valid_resume = false; durable_resume.reset(); }
            world = restricted;
        }
    }
    if (!world) { error = "No world is available"; return false; }
    const auto checkpoints = player.m_cp_stack;
    const bool after_death = durable_resume ? !durable_resume->alive : player.MenuResumeAfterDeath();
    const bool preserve_counts = valid_resume && player.IsInStartMenu() && !after_death;
    const auto reason = preserve_counts ? EPlayerSpawnReason::MenuResume
                      : valid_resume ? EPlayerSpawnReason::Respawn : EPlayerSpawnReason::Login;
    // Older runtime snapshots have no separate menu body record. The durable public-area
    // sample still contains the plane and collapse state captured before menu departure.
    if (!durable_resume && preserve_counts && !player.m_menu_resume_detachment &&
        CCharacterService::IsPublicArea(*world) && player.m_character_location &&
        player.m_character_location->map_key == world->GetMapName() && player.m_character_location->alive)
    {
        auto location = *player.m_character_location;
        location.has_position = false;
        if (!world->PallidEnabled()) location.plane = ECharacterPlane::Material;
        durable_resume = std::move(location);
    }
    // Live menu resume retains the existing checkpoint spawn rule while preserving plane and collapse state.
    if (!durable_resume && player.m_menu_resume_detachment &&
        (preserve_counts || player.m_menu_resume_detachment->HasDeferredLock()))
    {
        SCharacterLocation location;
        location.alive = !after_death;
        location.plane = player.m_menu_resume_plane == EWorldPlane::Pallid && world->PallidEnabled()
                           ? ECharacterPlane::Pallid : ECharacterPlane::Material;
        location.detachment = player.m_menu_resume_detachment->value;
        location.detachment_phase = static_cast<std::uint8_t>(player.m_menu_resume_detachment->phase);
        location.detachment_lock_remaining = player.m_menu_resume_detachment->lock_remaining;
        location.detachment_deferred_delta = player.m_menu_resume_detachment->deferred_delta;
        location.detachment_lock_slot = player.m_menu_resume_detachment->lock_slot;
        location.detachment_lock_slot_epoch = player.m_menu_resume_detachment->lock_slot_epoch;
        location.detachment_lock_rarity = player.m_menu_resume_detachment->lock_rarity;
        durable_resume = std::move(location);
    }
    if (!SpawnPlayer(player, *world, reason, durable_resume ? &*durable_resume : nullptr))
    { player.m_cp_stack=checkpoints; error="Failed to enter world"; return false; }
    // 返回菜单本身不消耗检查点次数；死亡后继续仍沿用正常重生规则。
    if (preserve_counts && player.GetWorld()==world) player.m_cp_stack=checkpoints;
    player.m_menu_resume_detachment.reset();
    CCharacterService::SaveLocation(player);
    return true;
}

bool CPlayerLifecycleService::SelectGardenFromMenu(CPlayer& player, IGameWorldResolver& worlds,
                                                   std::string& error) const
{
    if (!player.IsAuthenticated() || !player.IsInStartMenu() || player.GetEntity())
    { error = "Return to the start menu before selecting Garden"; return false; }
    if (player.IsTransitionActive() || CAccountDataStore::IsEconomyOperationActive())
    { error = "The current scene is busy; try again"; return false; }

    CGameWorld* garden = nullptr;
    const auto available = worlds.FindWorldsByMapName("garden");
    for (auto* candidate : available)
    {
        if (!candidate || !CCharacterService::IsPublicArea(*candidate) || !candidate->GetMap() || candidate->IsRecovering() || candidate->IsTicking() ||
            candidate->IsTransitionActive() || candidate->IsCombatEventActive()) continue;
        if (!garden || candidate == worlds.GetMainWorld()) garden = candidate;
    }
    if (!garden) { error = "Garden is unavailable"; return false; }
    if (player.WorldStayRemaining() > 0.f)
    {
        const auto stay = player.WorldStayScope();
        const auto* restricted = worlds.FindWorldById(stay.id);
        if (restricted && restricted->GetInstanceGeneration() == stay.generation && restricted != garden)
        { error = "You must remain in your current world"; return false; }
    }

    // This selects a fresh location for the next explicit EnterGame request.
    // Account progress and equipment keep their existing gameplay scope until entry.
    if (!CCharacterService::SelectFreshLocation(player, *garden))
    { error = "Unable to save Garden selection"; return false; }
    if (!player.RestoreStartMenuState(true, {garden->GetId(), garden->GetInstanceGeneration()}, false))
    { error = "Unable to select Garden"; return false; }
    player.m_cp_stack.clear();
    player.m_menu_resume_detachment.reset();
    return true;
}
