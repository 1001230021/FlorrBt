// Small deterministic DOM/RAF used by the real inventory/codex modules.
// Geometry models their fixed-height CSS grids, not browser layout/paint cost.
import assert from 'node:assert/strict';

export function createMockDOM({ width = 390, height = 844 } = {}) {
  const frames = new Map(), resizeObservers = [], mutationObservers = [];
  let nextFrame = 0, now = 0;
  const events = target => {
    const handlers = new Map();
    target.addEventListener = (name, fn, options) => {
      const list = handlers.get(name) || [];
      list.push({ fn, capture: options === true || !!options?.capture }); handlers.set(name, list);
    };
    target.removeEventListener = (name, fn) => handlers.set(name, (handlers.get(name) || []).filter(entry => entry.fn !== fn));
    target._dispatch = (event, capture) => {
      for (const entry of handlers.get(event.type) || []) if (entry.capture === capture) entry.fn(event);
    };
    target.emit = (type, values = {}) => {
      const event = { type, target, defaultPrevented: false, preventDefault() { this.defaultPrevented = true; }, ...values };
      const path = []; for (let node = event.target; node; node = node.parentElement) path.push(node);
      if (!path.includes(document)) path.push(document);
      for (const node of [...path].reverse()) node._dispatch?.(event, true);
      for (const node of path) node._dispatch?.(event, false);
      return event;
    };
    return target;
  };
  const document = events({ hidden: false, activeElement: null });
  const window = events({ innerWidth: width, innerHeight: height });
  function styleDeclaration() {
    const style = {};
    const property = key => key.startsWith('--') ? key : key.replace(/-([a-z])/g, (_, letter) => letter.toUpperCase());
    Object.defineProperties(style, {
      setProperty: { value(key, value) { this[property(key)] = String(value); } },
      cssText: {
        get() { return Object.entries(this).map(([key, value]) => `${key.replace(/[A-Z]/g, letter => '-' + letter.toLowerCase())}: ${value};`).join(' '); },
        set(text) {
          for (const key of Object.keys(this)) delete this[key];
          for (const declaration of text.split(';')) {
            const colon = declaration.indexOf(':');
            if (colon >= 0) this[property(declaration.slice(0, colon).trim())] = declaration.slice(colon + 1).trim();
          }
        },
      },
    });
    return style;
  }
  function element(tag = 'div') {
    const attrs = new Map();
    const node = events({
      tagName: tag.toUpperCase(), children: [], parentElement: null, className: '', dataset: {},
      style: styleDeclaration(),
      textContent: '', title: '', scrollTop: 0, scrollLeft: 0, clientTop: 0,
      clientWidth: 350, clientHeight: 180, offsetWidth: 260, offsetHeight: 150,
      replacements: 0, removals: 0, moves: 0, hidden: false, inert: false,
      setAttribute(key, value) { attrs.set(key, String(value)); },
      getAttribute: key => attrs.get(key) ?? null,
      contains(child) { for (let current = child; current; current = current.parentElement) if (current === this) return true; return false; },
      appendChild(child) { return this.insertBefore(child, null); },
      insertBefore(child, before) {
        if (child === before) return child;
        if (child.parentElement) child.moves++;
        child.remove();
        const index = before ? this.children.indexOf(before) : this.children.length;
        assert.ok(index >= 0); this.children.splice(index, 0, child); child.parentElement = this;
        return child;
      },
      replaceChildren(...children) { this.replacements++; for (const child of [...this.children]) child.remove(); for (const child of children) this.appendChild(child); },
      remove() {
        if (!this.parentElement) return;
        this.removals++; const list = this.parentElement.children;
        list.splice(list.indexOf(this), 1); this.parentElement = null;
      },
      querySelectorAll(selector) {
        return this.children.flatMap(child => [ ...(child.classList.contains(selector.slice(1)) ? [child] : []), ...child.querySelectorAll(selector) ]);
      },
      querySelector(selector) { return this.querySelectorAll(selector)[0] || null; },
      closest(selector) { return this.classList.contains(selector.slice(1)) ? this : this.parentElement?.closest(selector); },
      get firstElementChild() { return this.children[0] || null; },
      get lastElementChild() { return this.children.at(-1) || null; },
      get nextElementSibling() { const list = this.parentElement?.children || []; return list[list.indexOf(this) + 1] || null; },
      get isConnected() { return document.body?.contains(this) || false; },
      getBoundingClientRect() {
        let top = 100, height = 56;
        const grid = this.classList.contains('inventory-grid');
        if (grid || this.classList.contains('inventory-group')) {
          const section = grid ? this.parentElement : this, root = section.parentElement;
          if (root) {
            top += 5 - root.scrollTop;
            for (const sibling of root.children) {
              if (sibling === section) break;
              if (!sibling.classList.contains('inventory-group')) continue;
              top += sectionHeight(sibling);
            }
            height = Math.max(0, sectionHeight(section) - 10);
            if (grid && section.querySelector('.inventory-group-title')) { top += 22; height = Math.max(0, height - 22); }
          }
        }
        return { left: 50, right: 106, top, bottom: top + height, width: this.clientWidth, height };
      },
      focus() {
        const previous = document.activeElement;
        document.activeElement = this;
        previous?.emit('focusout', { relatedTarget: this }); this.emit('focusin');
      },
      setPointerCapture(id) { this.capture = id; this.emit('gotpointercapture', { pointerId: id }); },
      releasePointerCapture(id) { this.capture = null; this.emit('lostpointercapture', { pointerId: id }); },
      hasPointerCapture(id) { return this.capture === id; },
      getContext() { return null; },
    });
    node.classList = {
      contains: value => node.className.split(/\s+/).includes(value),
      toggle(value, enabled) {
        const set = new Set(node.className.split(/\s+/).filter(Boolean));
        if (enabled ?? !set.has(value)) set.add(value); else set.delete(value);
        node.className = [...set].join(' ');
      },
      add(...values) { for (const value of values) this.toggle(value, true); },
      remove(...values) { for (const value of values) this.toggle(value, false); },
    };
    return node;
  }
  function sectionHeight(section) {
    if (section.style.position === 'absolute') return 0;
    const grid = section.querySelector('.inventory-grid');
    const matches = grid?.style.gridTemplateRows?.match(/repeat\((\d+), ([\d.]+)px\)/);
    const rows = Number(matches?.[1] || 0), rowHeight = Number(matches?.[2] || 0);
    const mobile = document.body.classList.contains('mobile-ui');
    return (section.querySelector('.inventory-group-title') ? 22 : 0) + rows * rowHeight + Math.max(0, rows - 1) * (mobile ? 6 : 5) + (mobile ? 16 : 0) + 10;
  }
  document.createElement = element; document.body = element('body');
  document.body.classList.toggle('mobile-ui', width <= 720);
  const readStyle = node => {
    const mobile = document.body.classList.contains('mobile-ui');
    if (node.classList.contains('inventory-item')) return { width: mobile ? '56px' : '62px', height: mobile ? '56px' : '62px' };
    if (node.classList.contains('codex-cell')) return { width: '40px', height: '40px' };
    if (node.classList.contains('inventory-group')) return { marginBottom: '10px' };
    if (node.classList.contains('codex-grid')) return { gridTemplateColumns: Array(Number(node.style['--codex-columns'] || 11)).fill('40px').join(' '), rowGap: '6px', columnGap: '6px', paddingTop: '10px', paddingLeft: '4px' };
    if (node.classList.contains('inventory-grid')) {
      const cardWidth = mobile ? 56 : 62, gap = mobile ? 6 : 5;
      const available = node.parentElement?.parentElement?.clientWidth || 350;
      return { gridTemplateColumns: Array(Math.max(1, Math.floor((available - 8 + gap) / (cardWidth + gap)))).fill(`${cardWidth}px`).join(' '), rowGap: `${gap}px`, columnGap: `${gap}px`, paddingTop: mobile ? '8px' : '0px' };
    }
    return { paddingTop: '5px' };
  };
  const options = { document, window, readStyle,
    schedule(fn) { const id = ++nextFrame; frames.set(id, fn); return id; },
    cancel(id) { frames.delete(id); }, clock: () => now,
    ResizeObserver: class {
      constructor(fn) { this.fn = fn; this.targets = new Set(); resizeObservers.push(this); }
      observe(target) { this.targets.add(target); }
      unobserve(target) { this.targets.delete(target); }
      disconnect() { this.targets.clear(); }
    },
    MutationObserver: class {
      constructor(fn) { this.fn = fn; this.targets = new Set(); mutationObservers.push(this); }
      observe(target) { this.targets.add(target); }
      disconnect() { this.targets.clear(); }
    },
  };
  const tick = () => {
    const work = [...frames.values()]; frames.clear();
    for (const callback of work) callback(now);
  };
  return { element, document, window, options, frames, resizeObservers, mutationObservers, tick,
    advance(ms) { now += ms; },
    drain() { for (let i = 0; frames.size; i++) { assert.ok(i < 200, 'RAF must settle'); tick(); } },
    resize() { for (const observer of resizeObservers) if (observer.targets.size) observer.fn([]); },
    visibility() { for (const observer of mutationObservers) if (observer.targets.size) observer.fn([]); },
  };
}
