#pragma once
class CSnapshotService;
class CEntity;
struct ServerEntitySnap;

// 观察者使用完整的视觉投影；访问权限由调用者验证。
ServerEntitySnap BuildObserverSnapshot(const CSnapshotService& service, const CEntity& entity);
