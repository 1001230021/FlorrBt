#pragma once
#include "../../Persistence/account_store.h"

class CPlayer;

// Server-origin rewards use a separate durable sequence from client economy commands.
class CRewardService
{
  public:
    static SRewardGrantResult Grant(CPlayer& player, std::uint64_t sequence,
                                    std::span<const SInventoryItem> items, std::int64_t experience);
    static void ApplyProgress(CPlayer& player, const SRewardGrantResult& result);
};
