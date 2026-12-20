#pragma once

#include "../entity.h"
#include "../extension.h"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <variant>
#include <vector>

class CGameWorld;

// Copied identities survive entity removal. An empty character_id means the
// source was not a bound character (or was already gone), never guessed credit.
struct SGameplaySubject
{
    SEntityHandle entity;
    std::string character_id;
    std::string progress_scope;
};

struct SEnemyDefeated
{
    SGameplaySubject source;
    SEntityHandle target;
    std::uint8_t enemy_type = 0;
    ERarity rarity = ERarity::Null;
    std::uint32_t count = 1;
    std::string reason = "defeated";
};

struct SItemGranted
{
    SGameplaySubject recipient;
    std::uint8_t petal_type = 0;
    std::uint8_t rarity = 0;
    std::uint32_t count = 0;
    std::string grant_id;
    std::string reason;
};

struct SAreaEntered
{
    SGameplaySubject actor;
    SWorldHandle previous_world;
    std::string reason;
};

struct SInteractionCompleted
{
    SGameplaySubject actor;
    SEntityHandle target;
    std::string action_id;
    std::string request_id;
    std::uint64_t option_revision = 0;
    std::string reason;
};

using TGameplayFact = std::variant<SEnemyDefeated, SItemGranted, SAreaEntered, SInteractionCompleted>;

struct SGameplayFact
{
    const std::uint64_t sequence;
    const SWorldHandle world;
    const std::string area;
    const TGameplayFact payload;
};

struct SGameplayFactBatch
{
    SWorldHandle world;
    std::uint64_t latest_sequence = 0;
    bool history_lost = false;
    std::vector<std::shared_ptr<const SGameplayFact>> events;
};

// Main-thread, volatile fact history, separate from CCombatEventSystem's status
// batching. Subscribers own their cursor and read immutable values after rule
// commit; publishing never invokes callbacks or lends entity pointers. A gap
// must be reconciled by the subscriber. Durable rewards still need durable
// business receipts; this bounded history is not a transactional event bus.
class CGameplayEventStream
{
  public:
    explicit CGameplayEventStream(CGameWorld& world, std::size_t capacity = 1024);
    std::uint64_t Publish(TGameplayFact fact);
    SGameplayFactBatch ReadAfter(std::uint64_t sequence, std::size_t max_count = 128) const;
    // Clears volatile history without reusing event sequence numbers.
    void Reset();
  private:
    CGameWorld& m_world;
    const std::size_t m_capacity;
    std::uint64_t m_sequence = 0;
    std::deque<std::shared_ptr<const SGameplayFact>> m_events;
};

SGameplaySubject CaptureGameplaySubject(CGameWorld& world, const SEntityHandle& entity);
