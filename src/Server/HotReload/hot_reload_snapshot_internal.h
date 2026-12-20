#pragma once
#include "hot_reload_snapshot.h"
#include "mob_stats_snapshot.h"
#include "../Persistence/account_store.h"
#include "../../Engine/logger.h"
#include "../../Shared/tools.h"
#include "../../Shared/version.h"
#include "../Game/controllers/melee_controller.h"
#include "../Persistence/economy_codec.h"
#include "../../Engine/json_value.h"
#include <cstdlib>
#include "../Game/controllers/player_controller.h"
#include "../Game/controller_factory.h"
#include "../Game/chain.h"
#include "../Game/entities/blood_sacrifice_ritual.h"
#include "../Game/entities/drop.h"
#include "../Game/entities/flower.h"
#include "../Game/entities/ghost_flower.h"
#include "../Game/entities/mob.h"
#include "../Game/entities/expansion_mobs.h"
#include "../Game/entities/petals/petal.h"
#include "../Game/entities/petals/expansion_petals.h"
#include "../Game/entities/portal.h"
#include "../Game/entities/projectile.h"
#include "../Game/controllers/world_controller_factory.h"
#include "../Game/gameworld.h"
#include "../Game/player.h"
#include "../Game/talent.h"
#include "../Game/state_zone.h"
#include "../Game/states/states.h"
#include "../Game/extensions/weather_extension.h"
#include "../Game/extensions/weather_snapshot.h"
#include "../Game/gamecontext.h"
#include "../Game/zone_mob_tools.h"
#include "../Module/network_module.h"
#include "../Module/world_module.h"
#include "../server.h"
#include <algorithm>
#include <charconv>
#include <array>
#include <cmath>
#include <mutex>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace hot_reload_snapshot_detail
{
inline constexpr std::string_view snapshot_magic = "florrbt-hot-reload";
inline constexpr std::size_t max_snapshot_array_entries = 4096;
inline constexpr std::size_t max_snapshot_worlds = 1024;
inline constexpr std::size_t max_snapshot_entities_per_world = 65536;
inline constexpr std::size_t max_snapshot_players = 4096;
inline constexpr std::size_t max_snapshot_slots = 64;
inline constexpr std::size_t max_snapshot_states = 4096;
inline constexpr std::size_t max_snapshot_damage_entries = 65536;
inline constexpr std::size_t max_snapshot_checkpoints = 4096;
using TRewardFences = std::unordered_map<std::string, std::uint64_t>;
bool ReadKnownRarity(const CSnapshotReader& reader, std::string_view key, ERarity& rarity,
                     std::string_view context, std::string& error, bool allow_null = false);
bool ReadEntityRarity(const CSnapshotReader& reader, std::string_view key, ERarity& rarity,
                      bool& expensive, std::string_view context, std::string& error);
bool ValidateDeferredDetachment(const CSnapshotReader& reader, std::string& error);
bool ReadKnownMobType(const CSnapshotReader& reader, std::string_view key, EMobType& type,
                      std::string_view context, std::string& error);
bool ReadKnownPetalType(const CSnapshotReader& reader, std::string_view key, EPetalType& type,
                        std::string_view context, std::string& error, bool allow_none = false);
bool CheckSnapshotArrayLimit(const json_t* value, std::size_t limit, std::string_view label, std::string& error);
void CaptureDetachmentKey(const CSnapshotWriter& writer, const SDetachmentSourceKey& key);
bool RestoreDetachmentKey(const CSnapshotReader& reader, SDetachmentSourceKey& key, CGameWorld* world,
                          std::string& error);
CJsonOwner CaptureDetachmentField(const CDetachmentField& field, std::string& error);
bool RestoreDetachmentField(const CSnapshotReader& reader, CDetachmentField& field, CGameWorld* world,
                            std::string& error);
std::vector<SSnapshotSectionCodec>& SectionCodecs();
std::mutex& SectionCodecMutex();
const SSnapshotSectionCodec* FindSectionCodec(std::string_view key);
CJsonOwner FloatArray(const std::vector<float>& values);
CJsonOwner ByteArray(const std::vector<std::uint8_t>& values);
std::vector<float> ReadFloatArray(const json_t* value);
std::vector<std::uint8_t> ReadByteArray(const json_t* value);
void CaptureEntityCommon(const CEntity& entity, CSnapshotWriter& writer);
void RestoreEntityCommon(CEntity& entity, const CSnapshotReader& reader);
CJsonOwner CaptureController(const IController* controller);
std::unique_ptr<IController> CreateController(std::string_view key);
bool RestoreController(CMobBase& mob, const json_t* value, std::string& error);
CJsonOwner CaptureState(const CState& state, std::string& error);
std::unique_ptr<CState> RestoreState(CMobBase& owner, const json_t* value, std::string& error);
CJsonOwner CaptureFlower(const CFlower& flower);
bool RestoreFlower(CFlower& flower, const json_t* value, std::string& error);
CJsonOwner CaptureEntityFloatMap(const std::unordered_map<SEntityHandle, float, SEntityHandleHash>& values);
void RestoreEntityFloatMap(const json_t* value, const CGameWorld* world,
                           std::unordered_map<SEntityHandle, float, SEntityHandleHash>& destination);
void CaptureHandle(const CSnapshotWriter& writer, std::string_view prefix, const SEntityHandle& handle);
bool HasSerializedWorldIdentity(const CSnapshotReader& reader, std::string_view prefix);
CEntity* ResolveRestoredEntity(CGameWorld* world, int id, std::uint64_t generation);
SEntityHandle RestoreHandle(const CSnapshotReader& reader, std::string_view prefix, CGameWorld* world);
void CaptureProjectile(const CProjectile& projectile, CSnapshotWriter& writer);
void RestoreProjectile(CProjectile& projectile, const CSnapshotReader& reader);
CJsonOwner CaptureMob(const CMobBase& mob, std::string& error);
CJsonOwner CapturePetal(const CPetal& petal);
CJsonOwner CaptureEntity(const CEntity& entity, bool& ephemeral, std::string& error);
bool ReadEntityIdentity(const json_t* record, int& id, std::uint64_t& generation, std::string& error);
bool IsDependentEntityKind(std::string_view kind);
int DependentEntityRestoreStage(std::string_view kind);
bool RestoreMobInitialState(CMobBase& mob, const CSnapshotReader& data, std::string& error);
bool CreateIndependentEntity(CGameWorld& world, const json_t* record, std::string& error);
void RestorePetalRuntime(CPetal& petal, const CSnapshotReader& data, EPetalType type, ERarity rarity, bool expensive);
bool CreateDependentEntity(CGameWorld& world, const json_t* record, std::string& error);
CJsonOwner CaptureWorldController(const IGameController* controller);
bool RestoreWorldController(CGameWorld& world, const json_t* value, std::string& error);
CJsonOwner CaptureWorlds(CServer& server, std::string& error);
bool RestoreMobState(CServer& server, CGameWorld& world, const json_t* record, std::string& error);
bool MigrateWorlds(std::uint32_t version, json_t* data, std::string& error);
bool RestoreWorlds(CServer& server, const json_t* data, std::uint32_t version, ESnapshotRestorePhase phase,
                   std::string& error);
CJsonOwner CaptureProgressScope(const CPlayer& player, std::string& error, bool npc_inventory = false);
bool RestoreProgressScope(CPlayer& player, CGameWorld* world, const CSnapshotReader& reader, std::string& error,
                           bool npc_inventory = false);
CJsonOwner CapturePlayers(CServer& server, std::string& error);
bool RestorePlayers(CServer& server, const json_t* data, std::uint32_t version, ESnapshotRestorePhase phase,
                    std::string& error);
bool MigratePlayers(std::uint32_t version, json_t* data, std::string& error);
CJsonOwner CaptureRng(CServer&, std::string&);
bool RestoreWeatherDiurnal(CServer& server, const json_t* data, std::uint32_t version,
                           ESnapshotRestorePhase phase, std::string& error);
CJsonOwner CaptureExtensions(CServer& server, std::string&);
bool RestoreExtensions(CServer& server, const json_t* data, std::uint32_t version,
                       ESnapshotRestorePhase phase, std::string& error);
bool MigrateWeatherDiurnal(std::uint32_t from_version, json_t* data, std::string& error);
CJsonOwner CaptureTitanForgeCooldowns(CServer& server, std::string& error);
bool RestoreTitanForgeCooldowns(CServer& server, const json_t* data, std::uint32_t version,
                                ESnapshotRestorePhase phase, std::string& error);
bool MigrateTitanForgeCooldowns(std::uint32_t from_version, json_t* data, std::string& error);
bool RestoreRng(CServer&, const json_t* data, std::uint32_t version, ESnapshotRestorePhase phase, std::string& error);
CJsonOwner CaptureWorldTopology(CServer& server, std::string& error);
bool ReadWorldTopology(const json_t* data, IWorldModule::STopologySnapshot& result, std::string& error);
bool RestoreWorldTopology(CServer& server, const json_t* data, std::uint32_t version,
                          ESnapshotRestorePhase phase, std::string& error);
bool MigrateWorldTopology(std::uint32_t version, json_t* data, std::string& error);
void EnsureBuiltinSections();
bool IsKnownEntitySnapshotKind(std::string_view kind);
bool ValidateSnapshotStructure(CServer& server, const json_t* sections, std::string& error);
TRewardFences CurrentRewardFences();
CJsonOwner CaptureRewardFences();
bool ValidateRewardFences(const CSnapshotReader& reader, std::string& error);
}
