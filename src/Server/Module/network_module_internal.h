#pragma once
#include "network_module.h"
#include "../DevTools/dev_debug_service.h"
#include "../Auth/email_verification_service.h"
#include "../Persistence/account_store.h"
#include "../committed_console_output.h"
#include "../Persistence/unique_petal_registry.h"
#include "../../Engine/logger.h"
#include "../../Shared/drop_rate.h"
#include "../../Shared/mob_type.h"
#include "../../Shared/network_msg.h"
#include "../../Shared/petal_type.h"
#include "../../Shared/rarity.h"
#include "../../Shared/utf8.h"
#include "../Game/controllers/player_controller.h"
#include "../Game/extensions/player_feature_extensions.h"
#include "../Auth/account_link_service.h"
#include "../Game/entities/flower.h"
#include "../Game/entities/petals/petal.h"
#include "../Game/gamecontext.h"
#include "../Game/controllers/world_controller_factory.h"
#include "../Game/systems/detachment_field.h"
#include "../Game/player.h"
#include "../Game/systems/character_service.h"
#include "../Game/extensions/weather_view.h"
#include "../Game/talent.h"
#include "../report.h"
#include "network_rcon.h"
#include <SFML/Network.hpp>
#include <algorithm>
#include <array>
#include <charconv>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <condition_variable>
#include <exception>
#include <functional>
#include <limits>
#include <mutex>
#include <sstream>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace network_module_detail
{
inline constexpr std::string_view proxy_v1_prefix = "PROXY ";
inline constexpr size_t proxy_v1_max_header_size = 108;
bool IsLoopbackAddress(std::string_view address);
bool IsProxyPort(std::string_view text);
bool ParseProxyV1Header(std::string_view line, std::string& source_address);
uint16_t EncodeExpProgressBps(const CPlayerFlower& flower);
size_t PacketLengthAt(const std::vector<uint8_t>& buffer, size_t offset);
void CompactSentPackets(CPlayer& player);
size_t PendingSendBytes(const CPlayer& player);
size_t SnapshotBacklogSkipBytes();
bool IsSlotOperate(const ClientOperate& op);
std::string ToLower(std::string text);
std::string Trim(std::string_view text);
}
