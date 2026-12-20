#pragma once

#include "../../Persistence/account_store.h"
#include <optional>

class CGameWorld;
class CPlayer;
class IGameWorldResolver;

// Durable character state is independent of sockets and runtime world handles.
// Only public areas opt into location persistence; instances retain live-session rules.
class CCharacterService
{
  public:
    static void Bind(CPlayer& player);
    static std::optional<SCharacterLocation> CaptureLocation(const CPlayer& player);
    static bool SaveLocation(CPlayer& player);
    static bool SaveLocation(CPlayer& player, const SCharacterLocation& location);
    static void SampleLocation(CPlayer& player);
    static CGameWorld* ResolveLoginDestination(CPlayer& player, IGameWorldResolver& worlds,
                                               SCharacterLocation& location);
    static bool SelectFreshLocation(CPlayer& player, const CGameWorld& world);
    static bool IsPublicArea(const CGameWorld& world);
};
