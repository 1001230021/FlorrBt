# Parent 接线：装备拖拽

本模块未改 game.js、CSS、协议或 C++。新增 `equipment_drag.js`，以及两份测试；
`virtual_rows.js` 仅增加 `equipmentdragend` 的 pin 释放监听（已在真实 Edge 复现脚本取消后没有后续 pointer 事件时的 pin 泄漏）。

## 1. 导入、初始化和入口

加入导入。删除旧 `beginDrag`、`activateDrag`、`updateDrag`、`finishDrag`、`clearDrag` 实现。
保留 `makeDragGhost`、`dropTargetFromPoint`、`highlightDropTarget`、`performDrop`。

```js
import { createEquipmentDragController } from "./equipment_drag.js";

// 放在 inventoryView 初始化前。回调到事件发生时才读取后面的 mobileEquipment。
let equipmentInventoryScope = "";
let equipmentActorScope = "";
const equipmentDrag = createEquipmentDragController({
  state,
  canEdit: drag => !state.devDebugOpen && !loadoutEditingBlocked() && slotHasItem(drag.item),
  contextKey: () => JSON.stringify([
    sceneTerrain.epoch,
    state.worldId, state.worldGeneration,
    state.playerSessionGeneration,
    state.ownerEntityId,
    state.entities.get(state.ownerEntityId)?.snapshot?.entityGeneration ?? "",
    state.accountName,
    equipmentInventoryScope, equipmentActorScope,
    !!state.npcInventory, !!state.temporaryInventory,
  ]),
  copyItem: copySlot,
  makeGhost: makeDragGhost,
  positionGhost: positionDragGhost,
  dropTarget: dropTargetFromPoint,
  highlight: highlightDropTarget,
  performDrop,
  unequipSlot,
  clearSecondarySlot,
  setBackpackOpen: open => toggleBackpack(open),
  clearMobileSelection: () => {
    hidePetalInfoTooltip();
    mobileEquipment.reset();
    ui.mobileControls?.closeSlotActions?.();
    syncMobileEquipment(true);
  },
  window, document,
  clock: () => performance.now(),
  timers: window,
});

// Existing inventoryView / slot callbacks can keep the beginDrag symbol.
function beginDrag(event, element, source, index, item) {
  return equipmentDrag.begin(event, element, source, index, item);
}

// Keep existing world/death/revive/feature/return-to-menu cancellation call sites.
// Those transitions must not reopen an old world's backpack.
function clearDrag() {
  return equipmentDrag.cancel({ restoreBackpack: false, suppress: true });
}
```

`canEdit` 不应要求 `state.backpackOpen`：桌面激活仍临时关闭背包。
它可用 `drag.source/index/item` 检查当前库存数量或来源槽身份。无权限时 begin 不建手势，
长按、每次移动、松手和 50ms 的手势期间检查都会重新验证权限与 context。
context 必须是稳定 primitive，不能每次返回新对象，也不要纳入每次快照变化的 snapshotId。

## 2. 保存已接收的 inventory/actor scope

在现有 `ServerType.Inventory` handler 的消息有效性过滤之后、更新 inventory 之前加入：

```js
if (equipmentInventoryScope !== msg.inventoryScope ||
    equipmentActorScope !== (msg.actorScope || "")) {
  clearDrag();
  mobileEquipment.reset();
}
equipmentInventoryScope = msg.inventoryScope;
equipmentActorScope = msg.actorScope || "";
```

当前 `state.inventoryScope` 没有赋值，不能仅沿用旧 mobileEquipment 中的空值 fallback。
保留已有世界/owner 切换处的 `clearDrag()`；Welcome / disconnect / 返回菜单也应直接调用。
在这些边界同步取消可覆盖同一事件循环内 A→B→A 的快速切换；普通定时检查负责静止手势。

## 3. 替换 ghost 定位（沿用现有绘制）

```js
function positionDragGhost(drag) {
  if (!drag.ghost) return;
  const baseSize = 58;
  const size = drag.targetElement
    ? Math.max(30, Math.min(72, drag.targetElement.clientWidth || baseSize))
    : Math.round(baseSize * 1.1);
  drag.ghost.style.width = `${size}px`;
  drag.ghost.style.height = `${size}px`;
  drag.ghost.style.transform = `translate(${drag.ghostX}px, ${drag.ghostY}px)`;
}
```

`drag.x/y` 始终是手指/鼠标坐标，命中与 performDrop 用它；
`ghostX/Y` 是左上角绘制坐标，触屏为 `(x-32, y-88)`，桌面为 `(x+8, y+8)`。
激活时立即定位；触屏来源不加 `.dragging`，保留正常不透明度与连接关系，背包/真实 dock 不关闭。

## 4. pointer 绑定和旧长按菜单

替换 setupEvents 中旧拖拽绑定。鼠标位置和 tooltip 更新逻辑继续保留：

```js
window.addEventListener("pointermove", event => {
  equipmentDrag.move(event); // Always allow it to cancel after permissions change.
  if (state.devDebugOpen) return;
  updateMousePointer(event);
  syncPetalInfoTooltipHover();
}, { passive: false });
window.addEventListener("pointerup", equipmentDrag.finish);
```

删除旧 `window.pointercancel` 拖拽处理。控制器自带 pointercancel、lostpointercapture、blur、
visibilitychange、第二触点和 contextmenu 处理；保留这些事件中与输入按住/移动等有关的现有处理。
不要把 pointercancel 接到 finish。`finish()` 没有有效 pointerup 坐标时只取消，不装备。

当前槽位还调用 `bindTouchLongPress(button, ...)` 弹操作菜单，它的 450ms 定时器会和
300ms 拖拽竞争。若槽位使用新的触屏拖拽，移除该槽位上的旧 bindTouchLongPress 注册；
普通点击处理保持原样（现有 shouldSuppressClick 仍使用共享 state.suppressClickUntil）。
若产品决定保留槽位长按菜单，只在 beginDrag 包装中对 touch 且 source !== "inventory" 返回，
并保留槽位旧长按菜单；背包到真实槽位的拖拽不受影响。不要同时给同一来源启用两套长按。

另外有一个控制器自有的 capture-phase pointerup 监听：只为已取消但仍按住的那个 pointer
续期 click 抑制，防止取消数秒后再松手变成装备点击；它不提交 drop，不替代 parent 的 finish 绑定。

页面/控制器卸载时：

```js
equipmentDrag.destroy();
// If this is an actual teardown rather than a page unload, also remove the
// parent-owned pointermove/pointerup listeners using their saved function refs.
```

destroy / cancel / finish 均可重复调用。destroy 清理控制器自有的全部监听及定时器。
parent 持有的 pointermove/up 监听由 parent 自己移除。普通 cancel 默认恢复桌面拖前背包；
clearDrag 包装显式禁止跨场景恢复。激活后的结束与取消会抑制 click，短点不会抑制。

## 验证命令与范围

```powershell
node --test tools/test_equipment_drag.mjs
node tools/test_equipment_drag_browser.mjs
node tools/test_inventory_virtual_rows.mjs
node tools/test_virtual_rows.mjs
node tools/test_virtual_rows_dom.mjs
```

浏览器测试沿用项目现有 `build/render-qa/node_modules/playwright-core`，默认运行已安装的 Edge；
可用 `FLORRBT_BROWSER_EXECUTABLE` 指定 Chromium。测试使用 CDP 原生 touchStart/Move/End/Cancel，
加载实际 inventory_view/virtual_rows 与项目 CSS，不启动游戏、不发装备协议。

已覆盖短点、原生 pan-y 滚动、静止长按后 active-only nonpassive touchmove 阻止滚动、
ghost 立即定位与手指命中真实 dock、原生 pointercapture、过滤/滚动不 detach 来源、
原生及脚本取消释放 pin、跨 context 静止撤销。单元测试另覆盖最终 pointerup 坐标、
所有取消路径、重复结束、异常/重入、桌面关闭/恢复以及不缩短已有 click 抑制期限。
这是 Edge 触屏模拟的验证，不代表已在 Android/iOS 真机验证；完整游戏接线由 parent 集成后再验证。
