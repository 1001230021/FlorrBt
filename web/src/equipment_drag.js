// 控制器持有手势定时器、指针捕获和取消监听；调用方转发 pointermove/pointerup。
// contextKey 包含世界、身体代数和库存作用域，激活及提交前均重新校验。
// ghostX/ghostY 是预览坐标，x/y 始终是手指的实际落点。
export function createEquipmentDragController({
  state, canEdit, contextKey, copyItem, makeGhost, positionGhost,
  dropTarget, highlight, performDrop, unequipSlot, clearSecondarySlot,
  setBackpackOpen, clearMobileSelection = () => {},
  window: win = globalThis.window, document: doc = globalThis.document,
  clock = () => performance.now(), timers = win,
  longPressMs = 300, touchSlop = 10, mouseSlop = 5,
  clickSuppressMs = 300, contextCheckMs = 50,
} = {}) {
  let current = null, destroyed = false, suppressedPointer = null;
  const listeners = [];
  const touchOptions = { capture: true, passive: false };
  function listen(target, name, callback, options) {
    target.addEventListener(name, callback, options);
    listeners.push(() => target.removeEventListener(name, callback, options));
  }
  const prevent = event => { if (event?.cancelable !== false) event?.preventDefault(); };
  function valid(drag) {
    return !destroyed && current === drag && state.drag === drag &&
      !doc.hidden && doc.visibilityState !== "hidden" &&
      drag.element.isConnected !== false &&
      Object.is(drag.context, contextKey()) && canEdit(drag);
  }
  function suppressClick() {
    state.suppressClickUntil = Math.max(state.suppressClickUntil || 0, clock() + clickSuppressMs);
  }
  function suppressReleasedClick(event) {
    if (suppressedPointer !== null && event?.pointerId === suppressedPointer) {
      suppressClick();
      suppressedPointer = null;
    }
  }
  function clearTimers(drag) {
    for (const name of ["touchTimer", "contextTimer"]) {
      if (drag[name] !== null) timers.clearTimeout(drag[name]);
      drag[name] = null;
    }
  }
  function cleanup(drag, { restoreBackpack = true, suppress = drag.active } = {}) {
    if (current !== drag) return false;
    // 先撤销手势所有权，释放捕获时的 lostpointercapture 可能重入。
    current = null;
    clearTimers(drag);
    win.removeEventListener("touchmove", blockTouchMove, touchOptions);
    drag.element.removeEventListener("lostpointercapture", captureLost);
    if (suppress) {
      suppressClick();
      // 取消后手指可能仍按住；仅保留 ID，在松手时续期点击抑制。
      suppressedPointer = drag.pointerId;
    }
    drag.element.classList.remove("dragging");
    drag.ghost?.remove();
    // 高亮回调通过 state.drag 清理旧目标。
    if (state.drag === drag) {
      try { highlight(null, drag); }
      finally { state.drag = null; }
    }
    drag.targetElement?.classList.remove("drag-target");
    drag.targetElement = null;
    try {
      if (drag.element.hasPointerCapture?.(drag.pointerId))
        drag.element.releasePointerCapture(drag.pointerId);
    } catch { /* 浏览器可能已经结束该指针。 */ }
    // 浏览器可能推迟 lostpointercapture；显式释放虚拟行，避免无后续事件时残留。
    drag.element.dispatchEvent?.(new (win.CustomEvent || globalThis.CustomEvent)("equipmentdragend", {
      bubbles: true, detail: { pointerId: drag.pointerId },
    }));
    if (restoreBackpack && drag.closedBackpack && Object.is(drag.context, contextKey()) &&
        !state.backpackOpen) setBackpackOpen(true);
    return true;
  }
  function cancel(options) {
    return current ? cleanup(current, options) : false;
  }
  function ensureValid(drag) {
    if (valid(drag)) return true;
    cleanup(drag, { restoreBackpack: false, suppress: true });
    return false;
  }
  function watchContext(drag) {
    drag.contextTimer = timers.setTimeout(() => {
      drag.contextTimer = null;
      if (current === drag && ensureValid(drag)) watchContext(drag);
    }, contextCheckMs);
  }
  function render(drag) {
    const target = dropTarget(drag.x, drag.y, drag);
    highlight(target, drag);
    drag.targetElement = target?.element || null;
    drag.ghostX = drag.x + (drag.touch ? -32 : 8);
    drag.ghostY = drag.y + (drag.touch ? -88 : 8);
    positionGhost(drag);
  }
  function activate(drag) {
    if (!ensureValid(drag) || drag.active) return;
    drag.active = true;
    drag.touchPending = false;
    drag.touchTimer = null;
    try {
      clearMobileSelection();
      // 触屏保留来源卡片和真实装备栏。
      if (!drag.touch) drag.element.classList.add("dragging");
      drag.ghost = makeGhost(drag.item, drag);
      drag.ghost.style.pointerEvents = "none";
      doc.body.appendChild(drag.ghost);
      if (drag.touch) win.addEventListener("touchmove", blockTouchMove, touchOptions);
      try { drag.element.setPointerCapture?.(drag.pointerId); } catch { /* 捕获失败时仍由全局指针事件收尾。 */ }
      if (!drag.touch && drag.backpackWasOpen && state.backpackOpen) {
        drag.closedBackpack = true;
        setBackpackOpen(false);
      }
      render(drag); // 静止长按也立即定位预览。
    } catch (error) {
      cleanup(drag);
      throw error;
    }
  }
  function begin(event, element, source, index, item) {
    if (destroyed || current || state.drag || !event || event.isPrimary === false ||
        (event.button !== undefined && event.button !== 0) || !item ||
        element?.isConnected === false || !element ||
        !Number.isFinite(event.clientX) || !Number.isFinite(event.clientY)) return false;
    const drag = {
      pointerId: event.pointerId, pointerType: event.pointerType,
      source, index, item: copyItem(item), element, sourceElement: element,
      active: false, touch: event.pointerType === "touch",
      startX: event.clientX, startY: event.clientY, x: event.clientX, y: event.clientY,
      targetElement: null, ghost: null, context: contextKey(),
      backpackWasOpen: !!state.backpackOpen, closedBackpack: false,
      touchPending: event.pointerType === "touch", touchTimer: null, contextTimer: null,
    };
    if (!canEdit(drag) || doc.hidden || doc.visibilityState === "hidden") return false;
    if (suppressedPointer === drag.pointerId) suppressedPointer = null;
    current = state.drag = drag;
    element.addEventListener("lostpointercapture", captureLost);
    watchContext(drag);
    if (drag.touch) drag.touchTimer = timers.setTimeout(() => {
      drag.touchTimer = null;
      if (current === drag) activate(drag);
    }, longPressMs);
    return true;
  }
  function move(event) {
    const drag = current;
    if (!drag || event.pointerId !== drag.pointerId || !ensureValid(drag)) return false;
    if (!Number.isFinite(event.clientX) || !Number.isFinite(event.clientY)) return false;
    drag.x = event.clientX;
    drag.y = event.clientY;
    const distance = Math.hypot(drag.x - drag.startX, drag.y - drag.startY);
    if (drag.touchPending) {
      // 已进入滚动的手势不能再转为长按拖拽。
      if (distance >= touchSlop) cleanup(drag, { suppress: true });
      return false;
    }
    if (!drag.active && distance >= mouseSlop) activate(drag);
    if (current !== drag || !drag.active) return false;
    prevent(event);
    render(drag);
    return true;
  }
  function finish(event) {
    if (event?.type === "pointerup") suppressReleasedClick(event);
    const drag = current;
    if (!drag || (event && event.pointerId !== drag.pointerId)) return false;
    // 取消或缺失落点坐标时，不发送装备请求。
    if (!event || (event.type && event.type !== "pointerup") ||
        !Number.isFinite(event.clientX) || !Number.isFinite(event.clientY)) return cancel();
    if (!ensureValid(drag)) return false;
    drag.x = event.clientX;
    drag.y = event.clientY;
    const active = drag.active;
    const target = active ? dropTarget(drag.x, drag.y, drag) : null;
    if (active) prevent(event);
    // 先结束手势并释放捕获，装备回调可能重绘或重入。
    cleanup(drag);
    suppressReleasedClick(event);
    if (!active || !Object.is(drag.context, contextKey()) || !canEdit(drag)) return false;
    if (target) performDrop(target, drag);
    else if (drag.source === "primary") unequipSlot(drag.index);
    else if (drag.source === "secondary") clearSecondarySlot(drag.index);
    return true;
  }
  function blockTouchMove(event) {
    const drag = current;
    if (!drag?.touch || !drag.active || !ensureValid(drag)) return;
    // Pointer ID 与 Touch identifier 不通用，使用来源节点匹配；第二触点会取消拖拽。
    if (event.target !== drag.element && !drag.element.contains(event.target)) return;
    if (event.touches?.length > 1 || event.cancelable === false) {
      cancel(); // 已进入原生滚动，松手不能触发装备。
      return;
    }
    prevent(event);
  }
  function pointerCancelled(event) {
    if (current?.pointerId === event.pointerId) cancel();
    if (suppressedPointer === event.pointerId) suppressedPointer = null;
  }
  function captureLost(event) {
    if (current?.pointerId === event.pointerId) cancel({ suppress: true });
  }
  listen(win, "pointercancel", pointerCancelled, true);
  listen(win, "pointerup", suppressReleasedClick, true);
  listen(doc, "lostpointercapture", captureLost, true);
  listen(win, "blur", () => cancel({ suppress: true }));
  listen(doc, "visibilitychange", () => {
    if (doc.hidden || doc.visibilityState === "hidden") cancel({ suppress: true });
  });
  listen(win, "pointerdown", event => {
    if (current?.touch && event.pointerType === "touch" && event.pointerId !== current.pointerId)
      cancel({ suppress: true });
  }, true);
  listen(win, "contextmenu", event => {
    if (current?.touch && current.active && current.element.contains(event.target)) prevent(event);
  }, true);
  return { begin, move, finish, cancel, destroy() {
    if (destroyed) return;
    cancel({ restoreBackpack: false, suppress: true });
    destroyed = true;
    suppressedPointer = null;
    for (const remove of listeners.splice(0)) remove();
  } };
}
