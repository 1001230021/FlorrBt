#pragma once
#include <vector>

class CGameWorld;
class CMobBase;
class CPlayer;
struct SDropRate;

class COpenRewardService
{
  public:
    // 抽取后、堆叠与生成掉落实体前，按接收者装备转换掉落并检查库存拥有资格。
    // 唯一花瓣的所有权仍在拾取时通过既有事务处理。
    static void PersonalizeDropsForPlayer(std::vector<SDropRate>& drops, const CPlayer& player);
    static void OnMobSpawned(CGameWorld& world, CMobBase& mob);
    static void OnMobDefeated(CGameWorld& world, CMobBase& mob);
};
