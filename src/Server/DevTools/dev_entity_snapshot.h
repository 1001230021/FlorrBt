#pragma once
class CEntity;
class CSnapshotService;
struct json_t;

// 返回独立的值快照，调用方接管 JSON 所有权。
json_t* BuildDebugEntitySnapshot(const CEntity& entity, const CSnapshotService& snapshots, bool detailed = false);
