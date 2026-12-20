#include "network_module_internal.h"
#include "../Game/gameworld.h"

using namespace network_module_detail;

bool INetworkModule::QueueOwnerState(CPlayer& player)
{
    if (player.GetWorld() && player.GetWorld()->IsRecovering()) return false;
    ServerMessage msg;
    msg.type = ServerMessage::Type::OwnerState;
    msg.level = 1;
    msg.flags = (player.HasNpcInventory() ? owner_state_npc_inventory : 0) |
                (player.HasIsolatedInventory() ? owner_state_temporary_inventory : 0);
    msg.exp_progress_bps = 0;
    msg.talent_points = static_cast<uint16_t>(std::clamp(player.GetTalentPoints(), 0, static_cast<int>(UINT16_MAX)));
    for (const ITalent* talent : player.GetTalents())
    {
        if (!talent) continue;
        msg.talents.push_back({ talent->m_id, static_cast<uint8_t>(talent->m_rarity),
                                static_cast<uint8_t>(std::clamp(
                                    talent->m_rank, 0, static_cast<int>(std::numeric_limits<uint8_t>::max()))) });
    }

    auto* player_flower = dynamic_cast<CPlayerFlower*>(player.GetEntity());
    if (player_flower)
    {
        msg.level = static_cast<uint8_t>(
            std::clamp(player_flower->m_level, 0, static_cast<int>(std::numeric_limits<uint8_t>::max())));
        msg.exp_progress_bps = EncodeExpProgressBps(*player_flower);
    }

    auto* flower = dynamic_cast<CFlower*>(player.GetEntity());
    if (flower)
    {
        msg.owner_slots = CSnapshotService::BuildPrimarySlots(*flower);
        const IGameController* controller = flower->GameWorld() ? flower->GameWorld()->GetController() : nullptr;
        if (controller && controller->LocksPetalLoadout()) msg.flags = msg.flags.value_or(0) | owner_state_loadout_locked;
    }
    else msg.flags = msg.flags.value_or(0) | owner_state_loadout_locked;

    // 只在协议输出隐藏保存的副槽；不清空存档，也不把控制器临时卡片放回正式背包。
    const bool locked = (msg.flags.value_or(0) & owner_state_loadout_locked) != 0;
    std::vector<SInventoryItem> secondary_slots = locked ? std::vector<SInventoryItem>{}
        : CAccountDataStore::GetSecondarySlots(player.GetInventoryAccountName());
    if (locked) msg.secondary_slots.resize(msg.owner_slots.size());
    msg.secondary_slots.reserve(secondary_slots.size());
    for (const SInventoryItem& item : secondary_slots)
    {
        SOwnerPetalSlot slot;
        if (item.petal_type != 0 && item.rarity != 0)
        {
            slot.petal_type = item.petal_type;
            slot.rarity = item.rarity;
        }
        msg.secondary_slots.push_back(slot);
    }

    msg.petal_slots = static_cast<uint8_t>(std::min<size_t>(msg.owner_slots.size(), UINT8_MAX));
    msg.secondary_slots_count = static_cast<uint8_t>(std::min<size_t>(msg.secondary_slots.size(), UINT8_MAX));
    return QueueMessage(player, msg);
}

bool INetworkModule::QueueOwnerStateUpdate(CPlayer& player) { return QueueOwnerState(player); }

bool INetworkModule::QueueInventoryUpdate(CPlayer& player)
{
    const auto fence = player.HasIsolatedInventory() ? 0 : CAccountDataStore::CurrentSaveFence();
    for (auto& pending : m_economy_replies)
        if (!pending.result.receipt.request_id && player.MatchesSession(pending.session))
        {
            pending.result.receipt.required_save_generation = std::max(fence, pending.result.receipt.required_save_generation);
            pending.stage = 1; return true;
        }
    SPendingEconomyReply refresh{player.SessionRef(), player.GetInventoryAccountName(), {}, 1};
    refresh.result.receipt.required_save_generation = fence;
    m_economy_replies.push_back(std::move(refresh));
    return true;
}

bool INetworkModule::QueueInventory(CPlayer& player)
{
    ServerMessage msg;
    msg.type = ServerMessage::Type::Inventory;
    msg.inventory = CAccountDataStore::GetInventory(player.GetInventoryAccountName());
    msg.inventory_scope = player.GetInventoryAccountName();
    msg.inventory_actor_scope = InventoryActorScope(player);
    CAccountDataStore::GetEconomyCounters(msg.inventory_scope, msg.inventory_revision, msg.inventory_last_request);
    return QueueMessage(player, msg);
}

std::string INetworkModule::InventoryActorScope(const CPlayer& player) const
{
    const auto* entity = player.GetEntity();
    const auto* world = entity ? entity->GameWorld() : nullptr;
    if (!world || world->IsRecovering() || entity->IsMarkedForDes() ||
        (entity->IsDead() && !dynamic_cast<const CPlayerFlower*>(entity))) return {};
    return m_server.RuntimeIdentity() + ":" + std::to_string(world->GetInstanceGeneration()) + ":" +
        std::to_string(entity->Generation()) + ":" + std::to_string(entity->Id());
}

bool INetworkModule::QueueEconomyResult(CPlayer& player, const std::string& scope, const SEconomyDispatch& result)
{
    const auto& receipt = result.receipt;
    ServerMessage msg;
    msg.type = ServerMessage::Type::EconomyResult;
    msg.inventory_scope = scope; msg.inventory_revision = receipt.result_revision;
    msg.economy_request_id = receipt.request_id; msg.economy_operation = receipt.operation;
    msg.economy_outcome = receipt.outcome; msg.economy_recorded = result.has_receipt;
    msg.craft_success = receipt.craft.successes > 0; msg.craft_petal_type = receipt.craft.petal_type;
    msg.craft_rarity = receipt.craft.rarity; msg.craft_consumed = receipt.craft.consumed;
    msg.craft_items = receipt.craft.items;
    return QueueMessage(player, msg);
}

void INetworkModule::ProcessEconomyReplies()
{
    for (auto it = m_economy_replies.begin(); it != m_economy_replies.end();)
    {
        auto found = std::find_if(m_players.begin(), m_players.end(), [&](const auto& p) { return p && p->MatchesSession(it->session); });
        if (found == m_players.end()) { it = m_economy_replies.erase(it); continue; }
        auto& player = **found;
        if (!CAccountDataStore::EconomyReceiptCommitted(it->result.receipt)) { ++it; continue; }
        if (it->stage == 0 && QueueEconomyResult(player, it->scope, it->result)) ++it->stage;
        if (it->stage == 1 && QueueInventory(player)) ++it->stage;
        if (it->stage == 2 && QueueOwnerState(player)) ++it->stage;
        if (it->stage == 3) it = m_economy_replies.erase(it);
        else ++it;
    }
}

void INetworkModule::HandleEconomyRequest(CPlayer& player, const ClientEconomyRequest& request)
{
    if (!player.IsAuthenticated()) return;
    const auto session = player.SessionRef();
    const auto fingerprint = request.Fingerprint();
    if (std::any_of(m_economy_replies.begin(), m_economy_replies.end(), [&](const auto& reply) {
        return player.MatchesSession(reply.session) && reply.scope == request.context.inventory_scope &&
               reply.result.receipt.request_id == request.context.request_id &&
               reply.result.receipt.fingerprint == fingerprint;
    })) return;
    if (std::count_if(m_economy_replies.begin(), m_economy_replies.end(), [&](const auto& reply) {
        return player.MatchesSession(reply.session);
    }) >= 32) return; // 接收下一帧前由接收循环施加背压。

    std::vector<std::string> other_accounts;
    if (request.operation == EEconomyOperation::Forge)
        if (const auto* owner = CAccountDataStore::FindUniqueOwner(static_cast<EPetalType>(request.petal_type)))
            other_accounts.push_back(owner->owner);
    std::function<void()> install_loadout;
    SUniquePetalExchangeResult exchange;
    CTitanFlower* titan = nullptr;
    CAccountDataStore::CSaveBatch batch;
    // 先预留结果节点，再执行事务。
    m_economy_replies.push_back({session, request.context.inventory_scope, {}, 0});
    auto& pending = m_economy_replies.back();
    try
    {
        pending.result = CAccountDataStore::ExecuteEconomyRequest(player.GetInventoryAccountName(), request.context,
            request.operation, fingerprint, [&](SCraftResult& craft) {
                craft.petal_type = request.petal_type; craft.rarity = request.rarity;
                if (player.GetWorld() && player.GetWorld()->IsRecovering()) return EEconomyOutcome::Forbidden;
                if (request.operation == EEconomyOperation::Loadout || request.operation == EEconomyOperation::Forge)
                    if (request.context.actor_scope.empty() || request.context.actor_scope != InventoryActorScope(player))
                        return EEconomyOutcome::Forbidden;
                if (request.operation == EEconomyOperation::Loadout)
                {
                    if (!m_server.Extensions().CanUseFeature(player, "inventory", feature_access::edit)) return EEconomyOutcome::Forbidden;
                    auto* feature = m_server.Extensions().Globals().Find<IInventoryFeature>();
                    return feature ? feature->Apply(player, request.primary, request.secondary, &install_loadout) : EEconomyOutcome::Forbidden;
                }
                if (!FindPetalPrototype(static_cast<EPetalType>(request.petal_type))) return EEconomyOutcome::Invalid;
                if (request.operation == EEconomyOperation::Craft)
                {
                    auto* feature = m_server.Extensions().Globals().Find<ICraftFeature>();
                    const auto outcome = feature ? feature->Craft(player, request.petal_type, request.rarity, request.count, craft) : EEconomyOutcome::Forbidden;
                    craft.petal_type = request.petal_type; craft.rarity = request.rarity;
                    return outcome;
                }
                if (!m_server.Extensions().CanUseFeature(player, "craft", feature_access::forge)) return EEconomyOutcome::Forbidden;
                if (player.HasIsolatedInventory()) return EEconomyOutcome::Forbidden;
                if (request.count != 5 || request.rarity != static_cast<uint8_t>(ERarity::Super)) return EEconomyOutcome::Invalid;
                auto* entity = player.GetEntity();
                if (!entity || entity->IsDead()) return EEconomyOutcome::Forbidden;
                titan = dynamic_cast<CTitanFlower*>(entity->GameWorld()->FindClosestEntityByEdge(entity->Pos(),
                    game_config::titan_forge_range, [](const CEntity* candidate) {
                        const auto* value = dynamic_cast<const CTitanFlower*>(candidate);
                        return value && !value->IsMarkedForDes() && !value->IsDead();
                    }));
                const auto type = static_cast<EPetalType>(request.petal_type);
                if (!titan || !m_server.CanTitanForgePetal(type)) return EEconomyOutcome::Forbidden;
                if (!CAccountDataStore::HasItem(player.GetInventoryAccountName(), request.petal_type, request.rarity, 5))
                    return EEconomyOutcome::InsufficientItems;
                if (!CAccountDataStore::ExchangeUniquePetal(player.GetAccountName(), 5, request.petal_type, &exchange))
                    return EEconomyOutcome::InsufficientItems;
                craft.changed = true; craft.consumed = 5; craft.attempts = craft.successes = 1;
                craft.result_rarity = static_cast<uint8_t>(ERarity::Unique);
                craft.items = {{request.petal_type, craft.result_rarity, 1}};
                return EEconomyOutcome::Completed;
            }, other_accounts);
    }
    catch (...) { m_economy_replies.pop_back(); throw; }
    // 不可回滚后，运行时副作用只执行一次。
    if (!pending.result.newly_executed) return;
    if (install_loadout) install_loadout();
    const auto& craft = pending.result.receipt.craft;
    if (request.operation == EEconomyOperation::Craft && craft.successes)
    {
        player.ObtainPetalCard(craft.petal_type, craft.result_rarity, craft.successes, false);
        const auto rarity = static_cast<ERarity>(craft.result_rarity);
        if (!player.HasIsolatedInventory() && CServer::MeetsPetalReportRarity(rarity, game_config::min_craft_report_rarity))
            m_server.BroadcastPetalReport("crafted", rarity, GetPetalTypeName(request.petal_type), player.GetName());
    }
    if (request.operation == EEconomyOperation::Forge)
    {
        for (const auto& mutation : exchange.account_mutations)
            for (const auto& affected : m_players)
                if (affected && affected->GetInventoryAccountName() == mutation.account_name)
                {
                    if (auto* flower = dynamic_cast<CFlower*>(affected->GetEntity()))
                        for (auto index : mutation.cleared_primary_slots) flower->ForceUnequipPetal(index);
                    QueueInventoryUpdate(*affected);
                }
        titan->ReplaceForgedUniquePetal(static_cast<EPetalType>(request.petal_type));
        m_server.StartTitanForgeCooldown(static_cast<EPetalType>(request.petal_type));
        m_server.BroadcastPetalReport("forged", ERarity::Unique, GetPetalTypeName(request.petal_type), player.GetName());
    }
}

bool INetworkModule::QueueChat(CPlayer& player, const SChatEntry& chat)
{
    ServerMessage msg;
    msg.type = ServerMessage::Type::Chat;
    msg.chat.flag = chat.flag;
    msg.chat.player_id = chat.player_id;
    msg.chat.session_generation = chat.sender_session.generation;
    msg.chat.time = chat.system_time;
    msg.chat.player_name = chat.player_name;
    msg.chat.message = chat.message;
    return QueueMessage(player, msg);
}

bool INetworkModule::DeliverChat(CPlayer& player, const SChatEntry& chat)
{
    if (!player.IsConnected() || !player.IsAuthenticated()) return false;
    return QueueChat(player, chat);
}

bool INetworkModule::DeliverParty(CPlayer& player, const SPartyState& state)
{
    if (!player.IsConnected() || !player.IsAuthenticated()) return false;
    ServerMessage message; message.type = ServerMessage::Type::PartyState; message.party = state;
    return QueueMessage(player, message);
}
