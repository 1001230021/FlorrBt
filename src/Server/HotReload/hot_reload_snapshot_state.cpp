#include "hot_reload_snapshot_internal.h"

namespace hot_reload_snapshot_detail
{
void CaptureEntityCommon(const CEntity& entity, CSnapshotWriter& writer)
{
    writer.Field("id", entity.Id());
    writer.UInt64("generation", entity.Generation());
    writer.Field("pos", entity.Pos());
    writer.Field("prev_pos", entity.PrevPos());
    writer.Field("radius", entity.Radius());
    writer.Field("skip_world_tick", entity.SkipWorldTick());
    writer.Field("allow_skip_tick", entity.AllowSkipTick());
    writer.Field("tick_mode", static_cast<int>(entity.TickMode()));
    writer.Field("tick_horizon", entity.TickHorizon());
    writer.Field("world_plane", static_cast<int>(entity.Plane()));
    writer.Field("detachment", entity.Detachment().value);
    writer.Field("detachment_phase", static_cast<int>(entity.Detachment().phase));
    writer.Field("detachment_lock", entity.Detachment().lock_remaining);
    writer.Field("detachment_deferred_delta", entity.Detachment().deferred_delta);
    writer.Field("detachment_lock_slot", entity.Detachment().lock_slot);
    writer.UInt64("detachment_lock_slot_epoch", entity.Detachment().lock_slot_epoch);
    writer.Field("detachment_lock_rarity", entity.Detachment().lock_rarity);
    writer.Field("tags", entity.Tags());
    writer.Field("team", entity.Team());
    writer.Field("base_team", entity.BaseTeam());
    writer.Field("mass", entity.Mass());
    if (std::isfinite(entity.Health())) writer.Field("health", entity.Health());
    writer.Field("facing_angle", entity.FacingAngle());
    writer.Field("has_facing", entity.HasFacing());
    writer.Field("extra_hit_num", entity.EntityStats().extra_hit_num);
    CaptureHandle(writer, "last_damage_source", entity.LastDamageSource());
    writer.Field("defeat_notified", entity.DefeatNotified());
    const auto& visual = entity.Presentation();
    writer.Field("visual_action", static_cast<int>(visual.action));
    writer.Field("visual_variant", static_cast<int>(visual.variant));
    writer.Field("visual_sequence", static_cast<int>(visual.sequence));
    writer.Field("visual_elapsed", visual.elapsed);
    writer.Field("visual_duration", visual.duration);
    writer.Field("visual_aim", visual.aim_angle);
}

void RestoreEntityCommon(CEntity& entity, const CSnapshotReader& reader)
{
    entity.Pos() = reader.Vector2("pos", entity.Pos());
    entity.PrevPos() = reader.Vector2("prev_pos", entity.Pos());
    entity.Radius() = std::max(0.f, reader.Float("radius", entity.Radius()));
    entity.SkipWorldTick() = reader.Bool("skip_world_tick", entity.SkipWorldTick());
    entity.AllowSkipTick() = reader.Bool("allow_skip_tick", entity.AllowSkipTick());
    entity.TickMode() = static_cast<EEntityTickMode>(
        std::clamp(reader.Int("tick_mode", static_cast<int>(entity.TickMode())),
                   static_cast<int>(EEntityTickMode::Default), static_cast<int>(EEntityTickMode::PlayerVisible)));
    entity.TickHorizon() = std::max(0.f, reader.Float("tick_horizon", entity.TickHorizon()));
    SDetachmentState detachment = entity.Detachment();
    detachment.value = reader.Float("detachment", detachment.value);
    detachment.phase = static_cast<EDetachmentPhase>(std::clamp(reader.Int("detachment_phase",
        static_cast<int>(detachment.phase)), 0, static_cast<int>(EDetachmentPhase::Aggregate)));
    detachment.lock_remaining = reader.Float("detachment_lock", detachment.lock_remaining);
    detachment.deferred_delta = reader.Double("detachment_deferred_delta", 0.0);
    detachment.lock_slot = reader.Int("detachment_lock_slot", -1);
    detachment.lock_slot_epoch = reader.UInt64("detachment_lock_slot_epoch");
    detachment.lock_rarity = static_cast<std::uint8_t>(reader.UInt32("detachment_lock_rarity", 0));
    entity.RestorePlaneState(static_cast<EWorldPlane>(std::clamp(reader.Int("world_plane",
        static_cast<int>(entity.Plane())), 0, static_cast<int>(EWorldPlane::Pallid))), detachment);
    entity.Tags() = reader.UInt32("tags", entity.Tags());
    entity.SetTeam(reader.Int("base_team", reader.Int("team", entity.Team())));
    entity.Mass() = std::max(0.f, reader.Float("mass", std::max(0.f, entity.Mass())));
    if (reader.Has("health")) entity.Health() = reader.Float("health", entity.Health());
    entity.FacingAngle() = reader.Float("facing_angle", std::isfinite(entity.FacingAngle())
                                                            ? entity.FacingAngle()
                                                            : 0.f);
    entity.HasFacing() = reader.Bool("has_facing", entity.HasFacing());
    entity.EntityStats().extra_hit_num =
        std::max(0, reader.Int("extra_hit_num", std::max(0, entity.EntityStats().extra_hit_num)));
    SEntityPresentation visual;
    visual.action = static_cast<EEntityAnimation>(reader.Int("visual_action", 0));
    visual.variant = static_cast<std::uint8_t>(std::clamp(reader.Int("visual_variant", 0), 0, 255));
    visual.sequence = static_cast<std::uint16_t>(std::clamp(reader.Int("visual_sequence", 0), 0, 65535));
    visual.elapsed = reader.Float("visual_elapsed", 0.f);
    visual.duration = reader.Float("visual_duration", 0.f);
    visual.aim_angle = reader.Float("visual_aim", 0.f);
    entity.RestorePresentation(visual);
    entity.RestoreDamageAttribution(RestoreHandle(reader, "last_damage_source", entity.GameWorld()),
                                    reader.Bool("defeat_notified", false));
}

CJsonOwner CaptureController(const IController* controller)
{
    if (!controller) return {};
    CJsonOwner result = MakeJsonObject();
    CSnapshotWriter writer(result.get());
    writer.Field("type", controller->SnapshotKey());
    writer.Field("version", controller->SnapshotVersion());
    CJsonOwner data = MakeJsonObject();
    CSnapshotWriter data_writer(data.get());
    controller->CaptureSnapshot(data_writer);
    writer.Node("data", data.release());
    return result;
}

std::unique_ptr<IController> CreateController(std::string_view key)
{
    return CreateSnapshotController(key);
}

bool RestoreController(CMobBase& mob, const json_t* value, std::string& error)
{
    if (!value || json_is_null(value))
    {
        mob.SetController(nullptr);
        return true;
    }
    CSnapshotReader reader(value);
    std::string key = reader.String("type");
    const std::uint32_t version = reader.UInt32("version", 1);
    if (key.empty())
    {
        error = "Controller snapshot is missing its stable type key";
        return false;
    }

    // 旧萤火虫幼虫使用通用近战控制器；移动字段兼容，迁移类型标识以恢复专属技能调度。
    if (mob.GetMobType() == EMobType::FireflyLarva && key == "controller.melee")
        key = "controller.firefly_larva";
    if (mob.GetMobType() == EMobType::Ghost && key == "controller.expansion") key = "controller.ghost";

    IController* controller = mob.GetController();
    if (!controller || controller->SnapshotKey() != key)
    {
        std::unique_ptr<IController> replacement = CreateController(key);
        if (!replacement)
        {
            error = "No controller factory registered for " + key;
            return false;
        }
        mob.SetController(std::move(replacement));
        controller = mob.GetController();
    }

    CSnapshotReader data(reader.Node("data"));
    if (!data.IsValid())
    {
        error = "Controller " + key + " has invalid snapshot data";
        return false;
    }
    return controller->RestoreSnapshot(data, version, error);
}

CJsonOwner CaptureState(const CState& state, std::string& error)
{
    CJsonOwner result = MakeJsonObject();
    CSnapshotWriter writer(result.get());
    writer.Field("version", 2u);
    writer.Field("rule_managed", state.IsRuleManaged());
    writer.Field("timer", state.m_timer);
    writer.Field("rarity", static_cast<int>(state.m_rarity));

    if (const auto* debt = dynamic_cast<const CSpongeDebtState*>(&state))
    {
        writer.Field("type", "state.sponge_debt");
        CJsonOwner runtime = MakeJsonObject();
        CSnapshotWriter runtime_writer(runtime.get());
        debt->CaptureSnapshot(runtime_writer);
        writer.Node("debt_runtime", runtime.release());
    }
    else if (const auto* bur = dynamic_cast<const CBurArmorState*>(&state))
    {
        writer.Field("type", "state.bur_armor");
        writer.Field("reduction", bur->reduction);
    }
    else if (const auto* poison = dynamic_cast<const CPoisonState*>(&state))
    {
        writer.Field("type", "state.poison");
        writer.Field("basic_damage", poison->GetBasicDmg());
        const SEntityHandle& applier = poison->GetApplierRef();
        // 保留旧字段名，并补充世界身份以区分房间重建和 ID 复用。
        writer.Field("applier_id", applier.id);
        writer.UInt64("applier_generation", applier.generation);
        writer.Field("applier_world_id", applier.world_id);
        writer.UInt64("applier_world_instance_generation", applier.world_instance_generation);
    } else if (const auto* ban_slot = dynamic_cast<const CBanSlotState*>(&state))
    {
        writer.Field("type", "state.ban_slot");
        writer.Field("slot_index", ban_slot->GetSlotIndex());
    } else if (dynamic_cast<const CPincerSpeedReduceState*>(&state))
        writer.Field("type", "state.pincer_speed_reduce");
    else if (const auto* web = dynamic_cast<const CWebSpeedReduceState*>(&state))
    {
        writer.Field("type", "state.web_speed_reduce");
        writer.Field("multiplier", web->GetMultiplier());
    } else if (const auto* anti_heal = dynamic_cast<const CAntiHealState*>(&state))
    {
        writer.Field("type", "state.anti_heal");
        writer.Field("medic_multiplier", anti_heal->GetMedicMultiplier());
    } else if (dynamic_cast<const CNullificationState*>(&state))
        writer.Field("type", "state.nullification");
    else if (const auto* undead = dynamic_cast<const CUndeadState*>(&state))
    {
        writer.Field("type", "state.undead");
        writer.Field("source_slot", undead->SourceSlot());
    } else if (const auto* corruption = dynamic_cast<const CCorruptionState*>(&state))
    {
        writer.Field("type", "state.corruption");
        writer.Field("original_team", corruption->GetOriginalTeam());
    } else if (dynamic_cast<const CNoReviveState*>(&state))
        writer.Field("type", "state.no_revive");
    else if (dynamic_cast<const CInvincibleState*>(&state))
        writer.Field("type", "state.invincible");
    else if (dynamic_cast<const CSummonEmergenceState*>(&state))
        writer.Field("type", "state.summon_emergence");
    else if (dynamic_cast<const CDiggingState*>(&state))
        writer.Field("type", "state.digging");
    else if (dynamic_cast<const CPsionicConnectionState*>(&state))
        writer.Field("type", "state.psionic_connection");
    else if (const auto* hallucinogenic = dynamic_cast<const CHallucinogenicState*>(&state))
    {
        writer.Field("type", "state.hallucinogenic");
        writer.Field("parameter_mask", static_cast<int>(hallucinogenic->GetParameterMask()));
        writer.Field("effect_depth", hallucinogenic->GetEffectDepth());
        writer.Field("evolution_progress", hallucinogenic->GetEvolutionProgress());
        const auto& parameters = hallucinogenic->GetParameters();
        writer.Node("parameters", FloatArray(std::vector<float>(parameters.begin(), parameters.end())).release());
    }
    else if (dynamic_cast<const CPulseState*>(&state))
        writer.Field("type", "state.pulse");
    else
    {
        error = "Unregistered runtime state encountered while capturing snapshot";
        return {};
    }
    return result;
}

std::unique_ptr<CState> RestoreState(CMobBase& owner, const json_t* value, std::string& error)
{
    CSnapshotReader reader(value);
    const std::uint32_t version = reader.UInt32("version", 1);
    if (version != 1 && version != 2)
    {
        error = "Unsupported state snapshot version " + std::to_string(version);
        return {};
    }
    if (version >= 2 && !json_is_boolean(reader.Node("rule_managed")))
    { error = "State origin metadata is missing or invalid"; return {}; }
    const std::string type = reader.String("type");
    float timer = reader.Float("timer", endless);
    if (timer < 0.f && timer != endless) timer = 0.f;
    ERarity rarity = ERarity::Null;
    if (!ReadKnownRarity(reader, "rarity", rarity, "Runtime state", error)) return {};

    if (type == "state.sponge_debt")
    {
        auto state = std::make_unique<CSpongeDebtState>(&owner, rarity);
        const CSnapshotReader runtime(reader.Node("debt_runtime"));
        if (!runtime.IsValid() || !state->RestoreSnapshot(runtime, error))
        {
            if (error.empty()) error = "Invalid sponge debt state";
            return {};
        }
        state->m_timer = timer;
        return state;
    }
    if (type == "state.bur_armor")
        return std::make_unique<CBurArmorState>(&owner, std::max(0.f, reader.Float("reduction")), rarity, timer);
    if (type == "state.poison")
    {
        SEntityHandle applier_ref;
        applier_ref.id = reader.Int("applier_id", -1);
        applier_ref.generation = reader.UInt64("applier_generation");
        applier_ref.world_id = reader.UInt32("applier_world_id");
        applier_ref.world_instance_generation = reader.UInt64("applier_world_instance_generation");
        CEntity* applier = owner.GameWorld() ? owner.GameWorld()->ResolveEntity(applier_ref) : nullptr;
        if (!applier && owner.GameWorld() && !applier_ref.IsValid() && applier_ref.id >= 0 &&
            !HasSerializedWorldIdentity(reader, "applier"))
            applier = owner.GameWorld()->GetEntity(applier_ref.id);
        return std::make_unique<CPoisonState>(&owner, timer, reader.Float("basic_damage"), rarity, applier);
    }
    if (type == "state.ban_slot")
        return std::make_unique<CBanSlotState>(&owner, timer, reader.Int("slot_index", -1), rarity);
    if (type == "state.pincer_speed_reduce") return std::make_unique<CPincerSpeedReduceState>(&owner, timer, rarity);
    if (type == "state.web_speed_reduce")
    {
        float reference_mass = owner.GetFinalStats() ? owner.GetFinalStats()->mass : owner.Mass();
        return std::make_unique<CWebSpeedReduceState>(&owner, timer, reader.Float("multiplier", 1.f), reference_mass);
    }
    if (type == "state.anti_heal")
        return std::make_unique<CAntiHealState>(&owner, timer, rarity, reader.Float("medic_multiplier", 1.f));
    if (type == "state.nullification") return std::make_unique<CNullificationState>(&owner, timer, rarity);
    if (type == "state.undead")
        return std::make_unique<CUndeadState>(&owner, timer, rarity, reader.Int("source_slot", -1));
    if (type == "state.corruption")
    {
        auto state = std::make_unique<CCorruptionState>(&owner, timer, rarity);
        state->RestoreOriginalTeam(reader.Int("original_team", owner.Team()));
        return state;
    }
    if (type == "state.no_revive") return std::make_unique<CNoReviveState>(&owner, timer, rarity);
    if (type == "state.invincible") return std::make_unique<CInvincibleState>(&owner, timer, rarity);
    if (type == "state.digging") return std::make_unique<CDiggingState>(&owner, timer, rarity);
    if (type == "state.summon_emergence") return std::make_unique<CSummonEmergenceState>(&owner, timer, rarity);
    if (type == "state.psionic_connection")
        return std::make_unique<CPsionicConnectionState>(&owner, timer, rarity);
    if (type == "state.hallucinogenic")
    {
        const std::vector<float> parameters = ReadFloatArray(reader.Node("parameters"));
        CHallucinogenicState::parameter_array parameter_values{};
        for (size_t i = 0; i < parameter_values.size() && i < parameters.size(); ++i)
            parameter_values[i] = parameters[i];
        return std::make_unique<CHallucinogenicState>(
            &owner, timer, rarity, static_cast<std::uint8_t>(std::clamp(reader.Int("parameter_mask"), 0, 255)),
            reader.Float("effect_depth"), reader.Float("evolution_progress"), parameter_values);
    }
    if (type == "state.pulse") return std::make_unique<CPulseState>(&owner, timer, rarity);

    error = "No state factory registered for " + type;
    return {};
}

} // namespace hot_reload_snapshot_detail
