// Keyed, fixed-height grid rows. Only visible rows own connected card nodes;
// CSS grid tracks keep the full scroll extent without placeholder cards.
// render([{key, items, ...}]) keeps keyed groups/cards and unrelated root nodes.
// updateItem(record, item, false) may update cheap live data and return false to
// defer artwork until the budgeted call with prepare=true. The time budget is
// cooperative: a single card cannot be preempted. Pins/visible nodes beat LRU.
export function createVirtualRows({ root, keyOf, createGroup, updateGroup = () => {},
  createItem, updateItem, itemClass, isOpen = () => true, overscan = 1,
  maxPerFrame = 8, frameBudgetMs = 2, cacheLimit = 160,
  document: doc = globalThis.document, window: win = globalThis.window,
  readStyle = element => globalThis.getComputedStyle(element),
  schedule = callback => requestAnimationFrame(callback),
  cancel = handle => cancelAnimationFrame(handle), clock = () => performance.now(),
  ResizeObserver: Resize = globalThis.ResizeObserver,
  MutationObserver: Mutation = globalThis.MutationObserver } = {}) {
  const groups = new Map(), byElement = new WeakMap(), pointers = new Map();
  const listeners = [], oldAnchor = root.style.overflowAnchor;
  let order = [], frame = null, disposed = false, enabled = true, layoutDirty = true;
  let visible = false, serial = 0, metrics = null, savedScroll = null;
  root.style.overflowAnchor = "none";

  function open() {
    if (disposed || !enabled || !isOpen() || doc.hidden || root.isConnected === false) return false;
    for (let node = root; node; node = node.parentElement)
      if (node.hidden || node.inert || node.classList.contains("hidden") || node.getAttribute("aria-hidden") === "true" ||
          node.style.display === "none" || node.style.visibility === "hidden") return false;
    return true;
  }
  function stop() {
    if (frame !== null) cancel(frame);
    frame = null;
  }
  function request() {
    if (frame === null && open()) frame = schedule(flush);
  }
  function refresh() { layoutDirty = true; request(); }
  function syncVisibility(changes) {
    const next = open();
    if (!next) stop();
    else if (!visible || (Array.isArray(changes) && changes.some(change => change.target !== root &&
      (change.attributeName === "class" || change.attributeName === "style")))) refresh();
    visible = next;
  }
  function listen(target, name, callback, options) {
    target?.addEventListener(name, callback, options);
    listeners.push(() => target?.removeEventListener(name, callback, options));
  }
  function pinned(record) {
    return record.element === doc.activeElement || record.element.contains(doc.activeElement) ||
      [...pointers.values()].includes(record);
  }
  function recordAt(target) {
    for (let node = target; node && node !== root; node = node.parentElement) {
      const record = byElement.get(node);
      if (record) return record;
    }
    return null;
  }
  function release(event) { if (pointers.delete(event.pointerId)) request(); }
  listen(root, "pointerdown", event => {
    const record = recordAt(event.target);
    if (record) pointers.set(event.pointerId, record);
  }, true);
  listen(root, "gotpointercapture", event => {
    const record = recordAt(event.target);
    if (record) pointers.set(event.pointerId, record);
  }, true);
  listen(root, "lostpointercapture", release, true);
  // Script cancellation can precede the browser's deferred lostpointercapture.
  // Release only this gesture's pin; focus and other held pointers still win.
  listen(root, "equipmentdragend", event => release(event.detail || {}), true);
  listen(doc, "pointerup", release, true);
  listen(doc, "pointercancel", release, true);
  listen(win, "blur", () => { pointers.clear(); request(); });
  listen(root, "focusout", request);
  listen(root, "scroll", request, { passive: true });
  listen(win, "resize", refresh);
  listen(doc, "visibilitychange", syncVisibility);
  const resize = typeof Resize === "function" ? new Resize(refresh) : null;
  resize?.observe(root);
  const visibilityObserver = typeof Mutation === "function" ? new Mutation(syncVisibility) : null;
  for (let node = root; node; node = node.parentElement)
    visibilityObserver?.observe(node, { attributes: true, attributeFilter: ["class", "hidden", "aria-hidden", "inert", "style"] });

  const px = value => Number.parseFloat(value) || 0;
  function measure() {
    // One empty sizing probe reads existing responsive CSS, never builds SVGs.
    const first = order[0];
    if (!first) { layoutDirty = false; return; }
    // A new group may temporarily have no height. Capture before any forced
    // layout can clamp scrollTop, and restore only after all tracks exist.
    const scroll = savedScroll || { top: root.scrollTop, left: root.scrollLeft };
    const probe = doc.createElement("button");
    probe.className = itemClass;
    probe.tabIndex = -1;
    probe.setAttribute("aria-hidden", "true");
    Object.assign(probe.style, { position: "absolute", visibility: "hidden", pointerEvents: "none" });
    first.grid.appendChild(probe);
    const probeStyle = readStyle(probe);
    const height = px(probeStyle.height) || 62, width = px(probeStyle.width) || height;
    probe.remove();
    // Read all track widths before writing heights; then read group offsets once.
    const measurements = order.map(group => {
      const style = readStyle(group.grid);
      const tracks = (style.gridTemplateColumns || "").trim().split(/\s+/).filter(value => /^\d+(\.\d+)?px$/.test(value));
      const gap = px(style.rowGap), columnGap = px(style.columnGap);
      const columns = tracks.length || Math.max(1, Math.floor(((group.grid.clientWidth || root.clientWidth) + columnGap) / (width + columnGap)));
      return { group, columns, gap, padding: px(style.paddingTop),
        leftPadding: px(style.paddingLeft), columnStride: (px(tracks[0]) || width) + columnGap, width };
    });
    for (const { group, columns, gap, padding, leftPadding, columnStride, width } of measurements) {
      Object.assign(group, { columns, stride: height + gap, height, padding, leftPadding, columnStride, width });
      const rows = Math.ceil(group.items.length / columns);
      const template = rows ? `repeat(${rows}, ${height}px)` : "none";
      if (group.grid.style.gridTemplateRows !== template) group.grid.style.gridTemplateRows = template;
      for (const record of group.records.values()) if (record.element.parentElement === group.grid) position(record);
    }
    const rect = root.getBoundingClientRect();
    metrics = { height: root.clientHeight };
    const currentTop = root.scrollTop, border = root.clientTop || 0, rootStyle = readStyle(root);
    let contentBottom = px(rootStyle.paddingTop);
    for (const group of order) {
      const gridRect = group.grid === root ? rect : group.grid.getBoundingClientRect();
      group.top = group.grid === root ? group.padding : gridRect.top - rect.top + currentTop - border + group.padding;
      if (group.element === root) {
        const rows = Math.ceil(group.items.length / group.columns);
        contentBottom = Math.max(contentBottom, group.top + (rows ? (rows - 1) * group.stride + group.height : 0));
      } else {
        const box = group.element === group.grid ? gridRect : group.element.getBoundingClientRect();
        contentBottom = Math.max(contentBottom, box.bottom - rect.top + currentTop - border + px(readStyle(group.element).marginBottom));
      }
    }
    // Clamp against live content, not scrollHeight: the translated custom
    // scrollbar may temporarily retain overflow from the old scroll offset.
    // Restoring that obsolete offset would feed its scroll handler every frame.
    root.scrollTop = Math.min(scroll.top, Math.max(0, contentBottom + px(rootStyle.paddingBottom) - metrics.height));
    root.scrollLeft = scroll.left;
    savedScroll = null;
    layoutDirty = false;
  }

  function position(record) {
    const { group, element, index } = record;
    // A filtered-out focused/captured node stays connected until release, but
    // must not create implicit grid rows beyond the new scroll extent.
    element.style.position = index < 0 ? "absolute" : "";
    element.style.opacity = index < 0 ? "0" : "";
    element.style.pointerEvents = index < 0 ? "none" : "";
    element.style.gridRowStart = String(index < 0 ? 1 : Math.floor(index / group.columns) + 1);
    element.style.gridColumnStart = String(index < 0 ? 1 : index % group.columns + 1);
  }
  function mount(group, index, prepare = true) {
    const item = group.items[index], key = keyOf(item, group.model);
    let record = group.records.get(key);
    if (!record) {
      record = createItem(item);
      Object.assign(record, { group, key });
      group.records.set(key, record); byElement.set(record.element, record);
    }
    Object.assign(record, { item, index, used: ++serial });
    position(record);
    updateItem(record, item, prepare);
    if (record.element.parentElement !== group.grid) {
      const before = [...group.grid.children].find(node => {
        const other = byElement.get(node);
        return other && other.index > index;
      }) || null;
      group.grid.insertBefore(record.element, before);
    }
    return record;
  }
  function prune() {
    const detached = [];
    let total = 0;
    for (const group of groups.values()) for (const record of group.records.values()) {
      total++;
      if (record.element.parentElement !== group.grid && !pinned(record)) detached.push(record);
    }
    detached.sort((a, b) => a.used - b.used);
    for (const record of detached) {
      if (total <= cacheLimit) break;
      record.group.records.delete(record.key); total--;
    }
    for (const [key, group] of groups) if (!group.live && !group.records.size) {
      resize?.unobserve(group.grid);
      if (group.element !== root && group.element !== group.grid) resize?.unobserve(group.element);
      groups.delete(key);
    }
  }
  function wanted() {
    const tasks = [], top = root.scrollTop, bottom = top + metrics.height;
    for (const group of order) {
      const rows = Math.ceil(group.items.length / group.columns);
      const start = Math.max(0, Math.floor((top - group.top) / group.stride) - overscan);
      const end = Math.min(rows, Math.ceil((bottom - group.top) / group.stride) + overscan);
      group.wanted = new Set();
      for (let row = start; row < end; row++) for (let col = 0; col < group.columns; col++) {
        const index = row * group.columns + col;
        if (index >= group.items.length) break;
        const key = keyOf(group.items[index], group.model);
        group.wanted.add(key);
        const record = group.records.get(key);
        if (!record || record.element.parentElement !== group.grid || record.dirty)
          tasks.push({ group, index, outside: group.top + row * group.stride + group.height <= top || group.top + row * group.stride >= bottom });
      }
    }
    for (const group of groups.values()) {
      let hasPin = false;
      for (const record of group.records.values()) {
        if (pinned(record)) { hasPin = true; position(record); continue; }
        if (!group.live || !group.wanted.has(record.key)) record.element.remove();
      }
      if (!group.live && !hasPin && group.element !== root) group.element.remove();
    }
    return tasks.sort((a, b) => Number(a.outside) - Number(b.outside));
  }
  function flush() {
    frame = null;
    if (!open()) return;
    visible = true;
    if (layoutDirty) measure();
    if (!metrics || !(metrics.height > 0)) return; // ResizeObserver resumes after layout becomes measurable.
    const tasks = wanted(), start = clock();
    let count = 0;
    for (const task of tasks) {
      const record = mount(task.group, task.index);
      record.dirty = false;
      if (++count >= maxPerFrame || clock() - start >= frameBudgetMs) break;
    }
    prune();
    if (count < tasks.length) request();
  }

  function retireGroup(group, retired) {
    if (group.element === root) return;
    const style = group.element.style;
    if (retired && group.retiredStyle === null) {
      group.retiredStyle = style.cssText;
      // Absolute positioning alone still contributes scrollable overflow.
      // Keep the subtree connected (focus/capture), but give it a zero-size,
      // clipped containing block at the origin, including borders and margins.
      Object.assign(style, { position: "absolute", inset: "0 auto auto 0",
        width: "0", height: "0", minWidth: "0", minHeight: "0",
        margin: "0", padding: "0", border: "0", overflow: "hidden",
        contain: "strict", opacity: "0", pointerEvents: "none" });
    } else if (!retired && group.retiredStyle !== null) {
      // Restore authored shorthand declarations and !important priorities too.
      style.cssText = group.retiredStyle;
      group.retiredStyle = null;
    }
  }

  function render(models) {
    if (disposed) return;
    const canUpdate = open();
    const scrollBefore = savedScroll || { top: root.scrollTop, left: root.scrollLeft };
    const previousOrder = order;
    order = [];
    for (const group of groups.values()) group.live = false;
    for (const model of models) {
      let group = groups.get(model.key);
      if (!group) {
        const nodes = createGroup(model);
        group = { ...nodes, key: model.key, records: new Map(), columns: 1, wanted: new Set(), retiredStyle: null };
        group.originalRows = group.grid.style.gridTemplateRows;
        groups.set(model.key, group); resize?.observe(group.grid);
        if (group.element !== root && group.element !== group.grid) resize?.observe(group.element);
      }
      if (group.items?.length !== model.items.length) layoutDirty = true;
      Object.assign(group, { model, items: model.items, live: true });
      retireGroup(group, false);
      const indexes = new Map(model.items.map((item, index) => [keyOf(item, model), index]));
      for (const record of group.records.values()) {
        record.index = indexes.get(record.key) ?? -1;
        record.item = group.items[record.index] || null;
        record.dirty = !!record.item;
      }
      updateGroup(group, model);
      order.push(group);
    }
    if (previousOrder.length !== order.length || previousOrder.some((group, i) => group !== order[i])) layoutDirty = true;
    // Insert only missing/reordered sections. Never reparent a captured subtree.
    let before = null;
    for (const group of [...order].reverse()) {
      if (group.element !== root && group.element.nextElementSibling !== before &&
          ![...group.records.values()].some(pinned)) root.insertBefore(group.element, before);
      else if (group.element !== root && group.element.parentElement !== root) root.insertBefore(group.element, before);
      if (group.element !== root) before = group.element;
    }
    for (const group of groups.values()) {
      if (!group.live) {
        retireGroup(group, true);
        for (const record of group.records.values()) { record.item = null; record.index = -1; }
      }
      for (const record of group.records.values()) {
        if (!record.item && !pinned(record)) record.element.remove();
        if (record.item && record.element.parentElement === group.grid && canUpdate) {
          // Cheap live counts update synchronously; new artwork stays budgeted.
          record.dirty = updateItem(record, record.item, false) === false;
          if (!layoutDirty) position(record);
        }
      }
      const mounted = [...group.records.values()].filter(record => record.element.parentElement === group.grid);
      if (!group.live && !mounted.length && group.element !== root) group.element.remove();
      // Restore logical DOM order after name/filter changes without moving pins.
      let before = null;
      for (const record of mounted.sort((a, b) => b.index - a.index)) {
        if (record.element.nextElementSibling !== before && !pinned(record)) group.grid.insertBefore(record.element, before);
        before = record.element;
      }
    }
    if (layoutDirty) savedScroll = scrollBefore;
    syncVisibility(); request();
  }

  // Tab crosses unmounted rows (including between rarity groups). Browsers
  // retain their normal behavior when leaving either end of the list.
  listen(root, "keydown", event => {
    if (event.key !== "Tab" || event.ctrlKey || event.altKey || event.metaKey || !open()) return;
    const record = recordAt(event.target);
    if (!record || record.index < 0) return;
    let groupIndex = order.indexOf(record.group), index = record.index + (event.shiftKey ? -1 : 1);
    if (index < 0) { groupIndex--; index = (order[groupIndex]?.items.length || 0) - 1; }
    else if (index >= record.group.items.length) { groupIndex++; index = 0; }
    const group = order[groupIndex];
    if (!group || !group.items[index]) return;
    event.preventDefault();
    if (layoutDirty) measure();
    const next = mount(group, index);
    next.dirty = false;
    const y = group.top + Math.floor(index / group.columns) * group.stride;
    if (y < root.scrollTop) root.scrollTop = Math.max(0, y);
    else if (y + group.height > root.scrollTop + root.clientHeight) root.scrollTop = y + group.height - root.clientHeight;
    if (group.grid === root) {
      const x = group.leftPadding + (index % group.columns) * group.columnStride;
      if (x < root.scrollLeft) root.scrollLeft = Math.max(0, x);
      else if (x + group.width > root.scrollLeft + root.clientWidth) root.scrollLeft = x + group.width - root.clientWidth;
    }
    next.element.focus({ preventScroll: true });
    request();
  });

  return { render, refresh,
    setVisible(value) { enabled = !!value; syncVisibility(); },
    dispose() {
      stop(); disposed = true;
      resize?.disconnect(); visibilityObserver?.disconnect();
      for (const remove of listeners) remove();
      pointers.clear();
      for (const group of groups.values()) {
        for (const record of group.records.values()) record.element.remove();
        retireGroup(group, false);
        group.grid.style.gridTemplateRows = group.originalRows || "";
        if (group.element !== root) group.element.remove();
      }
      root.style.overflowAnchor = oldAnchor || "";
      groups.clear(); order = [];
    },
  };
}
