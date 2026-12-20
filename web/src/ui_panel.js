import { transitionPanel } from "./panel_motion.js";

export class UiPanelManager {
  constructor() {
    this.panels = new Map();
    this.openOrder = new Map();
    this.sequence = 0;
  }

  register(panel) {
    if (!panel?.id) throw new Error("UI panel requires an id");
    if (this.panels.has(panel.id))
      throw new Error(`Duplicate UI panel id: ${panel.id}`);
    this.panels.set(panel.id, panel);
    panel.manager = this;
    return panel;
  }

  closeGroup(group, except = null) {
    for (const panel of this.panels.values()) {
      if (panel !== except && panel.group === group) panel.setOpen(false);
    }
  }

  isAnyOpen(group) {
    for (const panel of this.panels.values()) {
      if (panel.group === group && panel.isOpen()) return true;
    }
    return false;
  }

  closeAll() {
    for (const panel of this.panels.values()) panel.setOpen(false);
  }

  noteOpen(panel) {
    this.openOrder.set(typeof panel === 'string' ? panel : panel.id, ++this.sequence);
  }

  registerDismissable({ id, root = null, isOpen, dismiss, canDismiss = () => true, priority = 0, group = 'overlay' }) {
    return this.register({ id, root, group, priority, isOpen,
      dismiss() { if (canDismiss()) dismiss(); },
      setOpen(open) { if (open === false && isOpen() && canDismiss()) dismiss(); },
    });
  }

  closeTop() {
    const open = [...this.panels.values()].filter(panel => panel.isOpen());
    const layers = panel => {
      const root = typeof panel.root === "function" ? panel.root() : panel.root;
      if (!root || !globalThis.getComputedStyle) return [panel.priority || 0];
      const result = [];
      for (let element = root; element; element = element.parentElement) {
        const z = parseInt(getComputedStyle(element).zIndex);
        if (Number.isFinite(z)) result.unshift(z);
      }
      return result.length ? result : [0];
    };
    const stack = new Map(open.map(panel => [panel, layers(panel)]));
    open.sort((a, b) => {
      const left = stack.get(a), right = stack.get(b);
      for (let i = 0; i < Math.max(left.length, right.length); i++) {
        const difference = (right[i] || 0) - (left[i] || 0);
        if (difference) return difference;
      }
      return (this.openOrder.get(b.id) || 0) - (this.openOrder.get(a.id) || 0);
    });
    const panel = open[0];
    if (!panel) return false;
    if (panel.dismiss) panel.dismiss(); else panel.setOpen(false);
    return true;
  }

  bindEscape({ target = window, enabled = () => true } = {}) {
    this.unbindEscape?.();
    const handle = event => {
      if (event.key !== 'Escape' || event.defaultPrevented || !enabled()) return;
      if (event.repeat) { event.preventDefault(); event.stopImmediatePropagation(); return; }
      if (!this.closeTop()) return;
      event.preventDefault();
      event.stopImmediatePropagation();
    };
    target.addEventListener('keydown', handle, true);
    return this.unbindEscape = () => target.removeEventListener('keydown', handle, true);
  }
}

export class UiPanel {
  constructor({
    id,
    root,
    state,
    stateKey,
    manager = null,
    group = "main",
    exclusive = true,
    openClass = "open",
    trigger = null,
    focusTarget = null,
    onOpen = null,
    onClose = null,
    onChange = null,
    onDismiss = null,
    animate = true,
  }) {
    if (!id || !root || !state || !stateKey)
      throw new Error("UI panel requires id, root, state, and stateKey");

    this.id = id;
    this.root = root;
    this.state = state;
    this.stateKey = stateKey;
    this.group = group;
    this.exclusive = exclusive;
    this.openClass = openClass;
    this.trigger = trigger;
    this.focusTarget = focusTarget;
    this.onOpen = onOpen;
    this.onClose = onClose;
    this.onChange = onChange;
    this.onDismiss = onDismiss;
    this.animate = animate;
    this.manager = null;

    manager?.register(this);
    this.syncDom();
  }

  isOpen() {
    return !!this.state[this.stateKey];
  }

  syncDom() {
    const open = this.isOpen();
    this.root.classList.toggle(this.openClass, open);
    this.root.setAttribute("aria-hidden", open ? "false" : "true");
    this.root.inert = !open;
    this.trigger?.classList.toggle("active", open);
    this.trigger?.setAttribute("aria-pressed", open ? "true" : "false");
  }

  setOpen(force) {
    const next = typeof force === "boolean" ? force : !this.isOpen();
    if (next === this.isOpen()) return next;

    if (next && this.exclusive) this.manager?.closeGroup(this.group, this);
    this.state[this.stateKey] = next;
    if (next) this.manager?.noteOpen(this);
    if (this.animate) transitionPanel(this.root, next, () => this.syncDom());
    else { this.syncDom(); this.root.inert = !next; }

    if (next) this.onOpen?.(this);
    else {
      this.onClose?.(this);
      this.focusTarget?.focus?.();
    }
    this.onChange?.(next, this);
    return next;
  }

  toggle(force) {
    return this.setOpen(force);
  }

  dismiss() {
    if (this.onDismiss?.() === true) return;
    this.setOpen(false);
  }

  contains(target) {
    return !!this.root.contains(target);
  }
}
