# Open 世界规则

这里保留默认开放世界 `COpenController`，以及它使用的 `open_world_rules`、`open_spawn_director`、`open_reward_service` 和 `spawn_rules`。

所有附属世界玩法（非 Open）及其专属辅助代码放在 [`../controllers/<name>/`](../controllers/README.md)。统一工厂为 [`../controllers/world_controller_factory.h/.cpp`](../controllers/world_controller_factory.h)。不要在本目录继续新增附属玩法。
