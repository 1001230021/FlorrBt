import assert from 'node:assert/strict';
import { createInventoryView } from '../web/src/inventory_view.js';
import { createMockDOM } from './mock_virtual_dom.mjs';

const env = createMockDOM({ width: 390, height: 844 });
const previousDocument = globalThis.document;
globalThis.document = env.document;
const root = env.element(), panel = env.element(), scrollbar = env.element();
root.className = 'inventory-list'; scrollbar.className = 'custom-scrollbar';
env.document.body.appendChild(panel); panel.appendChild(root); root.appendChild(scrollbar);
let stacks = 0, copy = 1, open = true, stacked = false, selected = null, drag = null;
let cost = 0, simulateLayoutClamp = false;
const group = items => stacked ? [{ showHeader: false, items }] :
  [...new Set(items.map(item => item.rarity))].map(rarity => ({ rarity, showHeader: true, items: items.filter(item => item.rarity === rarity) }));
const view = createInventoryView({
  groupInventoryItems: items => items.length ? group(items) : [],
  makePetalStack(type, rarity, count) {
    stacks++; env.advance(cost);
    const stack = env.element('span'), img = env.element('img');
    stack.className = 'petal-stack'; img.src = `native-${type}-${rarity}.svg`; stack.appendChild(img);
    if (count > 1) { const badge = env.element('span'); badge.className = 'petal-count'; stack.appendChild(badge); }
    return stack;
  },
  effectivePetalCardCopy: () => copy, getPetalDisplayName: type => `Petal ${type}`,
  formatPetalItem: (type, rarity, count) => `${type}:${rarity}:${count}`,
  attachPetalInfoTooltip() {}, beginDrag: (event, button, source, index, item) => { drag = { button, item }; },
  shouldSuppressClick: () => false, equipFromInventory: item => { selected = item; },
  isOpen: () => open, virtualRowsOptions: { ...env.options, readStyle(element) {
    if (simulateLayoutClamp) { root.scrollTop = 0; root.scrollLeft = 0; simulateLayoutClamp = false; }
    return env.options.readStyle(element);
  } },
});
const items = Array.from({ length: 240 }, (_, i) => ({ petalType: i % 120 + 1, rarity: Math.floor(i / 120) + 1, count: 2 }));
const cards = () => root.querySelectorAll('.inventory-item');
const scroll = y => { root.scrollTop = y; root.emit('scroll'); };

view.render(root, items);
assert.equal(stacks, 0, 'first open must not synchronously build all SVG stacks');
env.tick(); assert.equal(stacks, 8, 'one frame has a shared eight-card cap across groups');
env.drain();
const initial = stacks;
assert.equal(cards().length, 20, '390px viewport: three visible rows plus one overscan row');
assert.equal(root.querySelectorAll('.inventory-group').length, 2);
assert.equal(root.querySelectorAll('.inventory-grid')[1].children.length, 0, 'offscreen rarity has no cards');
assert.equal(root.querySelector('.inventory-grid').style.gridTemplateRows, 'repeat(24, 56px)');
assert.equal(scrollbar.parentElement, root);

const first = cards()[0], art = first.firstElementChild;
const originalRemovals = first.removals;
first.focus(); first.classList.add('dragging');
items[0] = { ...items[0], count: 123 };
view.render(root, items);
assert.equal(first.querySelector('.petal-count').textContent, 'x123');
first.emit('click'); assert.equal(selected.count, 123);
first.emit('pointerdown', { pointerId: 7, button: 0 });
assert.equal(drag.item.count, 123);
first.setPointerCapture(7);
env.drain();
assert.equal(stacks, initial);
assert.equal(first.firstElementChild, art);
assert.equal(first.removals, originalRemovals);
assert(first.classList.contains('dragging'), 'count changes retain the active drag class');

scroll(1200); scroll(1450); scroll(1600);
assert.equal(env.frames.size, 1, 'rapid scrolling coalesces into one RAF');
env.drain();
assert(first.isConnected && first.hasPointerCapture(7));
assert.equal(env.document.activeElement, first);
assert.equal(first.removals, originalRemovals, 'focused/captured nodes are never detached or reparented');
assert(cards().length <= 31, 'DOM remains bounded while a remote row is pinned');
assert(cards().some(card => card.title.includes(':2:')), 'second rarity becomes visible');
assert(!cards().some(card => card.title.startsWith('50:1:')), 'intermediate fast-scroll rows were never built');

// Offscreen data updates are applied when a cached node comes back.
items[1] = { ...items[1], count: 88 };
view.render(root, items); env.drain();
const beforeReturn = stacks;
scroll(0); env.drain();
assert.equal(cards()[0], first);
assert.equal(stacks, beforeReturn, 'recent cards are reused by identity on scroll-back');
assert.equal(cards()[1].querySelector('.petal-count').textContent, 'x88');
assert.equal(root.scrollTop, 0);

// A filtered-out interaction target survives until both focus and pointer end.
view.render(root, items.filter(item => item !== items[0])); env.drain();
assert(first.isConnected && first.hasPointerCapture(7));
selected = null; first.emit('click'); assert.equal(selected, null, 'removed item must not equip stale inventory');
assert.equal(first.style.position, 'absolute', 'removed pins cannot extend grid height');
env.document.body.focus(); env.document.emit('pointerup', { pointerId: 7 });
first.releasePointerCapture(7); env.drain();
assert.equal(first.parentElement, null);
view.render(root, items); env.drain();
assert.equal(cards()[0], first, 'filter restoration reuses the keyed node');

// Tab must reach a row that has no card nodes, and resume normal exit at ends.
const lastVisible = cards().at(-1);
lastVisible.focus();
const tab = lastVisible.emit('keydown', { key: 'Tab' });
assert(tab.defaultPrevented);
assert.equal(env.document.activeElement.title, '21:1:2');
assert(root.scrollTop > 0);
env.drain();
const shift = env.document.activeElement.emit('keydown', { key: 'Tab', shiftKey: true });
assert(shift.defaultPrevented); assert.equal(env.document.activeElement.title, '20:1:2');
env.document.body.focus();

// Zero-sized/hidden panels do no work, including mid-batch close and reopen.
scroll(900); assert(env.frames.size > 0);
view.setVisible(root, false); assert.equal(env.frames.size, 0);
const beforeHidden = stacks;
open = false; view.render(root, items); env.resize(); root.emit('scroll'); env.drain();
assert.equal(stacks, beforeHidden); assert.equal(env.frames.size, 0);
open = true; view.setVisible(root, true); env.drain(); assert(stacks > beforeHidden);
scroll(3000); panel.setAttribute('aria-hidden', 'true'); env.visibility();
assert.equal(env.frames.size, 0, 'actual panel visibility also cancels pending work');
panel.setAttribute('aria-hidden', 'false'); env.visibility(); env.drain();
env.document.hidden = true; env.document.emit('visibilitychange');
view.refresh(root); assert.equal(env.frames.size, 0);
env.document.hidden = false; env.document.emit('visibilitychange'); env.drain();

// Resize responds to actual grid tracks and preserves the scroll offset.
scroll(250); env.drain();
env.window.innerWidth = 1200; env.document.body.classList.remove('mobile-ui'); root.clientWidth = 650; env.resize(); env.drain();
assert.equal(root.querySelector('.inventory-grid').style.gridTemplateRows, 'repeat(14, 62px)');
assert.equal(root.scrollTop, 250);
assert(cards().length < 100);

// Artwork changes obey the time budget, even on already mounted cards.
cost = 3; copy++;
const beforeCopy = stacks;
view.render(root, items); assert.equal(stacks, beforeCopy);
env.tick(); assert.equal(stacks - beforeCopy, 1, 'one slow card yields after exceeding 2ms');
env.drain(); cost = 0;

// Stacked variants retain native SVG layers and badges; switching modes keeps
// a captured old-group node connected until capture ends.
const old = cards()[0], oldGroup = old.closest('.inventory-group');
oldGroup.style.minHeight = '12px'; oldGroup.style.setProperty('--pin-test', 'keep');
const oldGroupStyle = oldGroup.style.cssText, oldRemovals = old.removals;
old.emit('pointerdown', { pointerId: 9 }); old.setPointerCapture(9);
stacked = true; scroll(0);
const variants = [items[0], { ...items[0], rarity: 4 }, { ...items[0], rarity: 5 }];
view.render(root, [{ ...items[0], typeStack: variants }]); env.drain();
assert(old.isConnected && old.hasPointerCapture(9));
assert.equal(oldGroup.style.width, '0'); assert.equal(oldGroup.style.height, '0');
assert.equal(oldGroup.style.minHeight, '0'); assert.equal(oldGroup.style.overflow, 'hidden');
assert.equal(oldGroup.style.contain, 'strict');
const stackCard = cards().find(card => card.classList.contains('type-stacked'));
assert.equal(stackCard.firstElementChild.children.length, 3);
assert.equal(stackCard.querySelectorAll('.petal-stack').length, 3);
stacked = false; view.render(root, items); env.drain();
assert.equal(old.closest('.inventory-group'), oldGroup);
assert.equal(oldGroup.style.cssText, oldGroupStyle, 'restoring the group restores its original inline styles');
assert.equal(old.removals, oldRemovals); assert(old.hasPointerCapture(9));
stacked = true; view.render(root, [{ ...items[0], typeStack: variants }]); env.drain();
assert.equal(oldGroup.style.height, '0', 'repeated retirement does not replace the saved style with collapsed styles');
old.releasePointerCapture(9); env.drain(); assert.equal(old.parentElement, null);

// Force the same early layout clamp a browser can apply to a newly empty group.
root.scrollTop = 250; root.scrollLeft = 12;
stacked = false; simulateLayoutClamp = true;
view.render(root, items); env.drain();
assert.equal(root.scrollTop, 250, 'structural layout restores the pre-mutation scroll offset');
assert.equal(root.scrollLeft, 12);

view.render(root, []); env.drain(); assert.equal(cards().length, 0);
assert(root.classList.contains('hidden')); assert.equal(scrollbar.parentElement, root);
stacked = false; view.render(root, items); env.drain(); assert(cards().length > 0);
view.dispose(root);
assert.equal(env.frames.size, 0); assert.equal(root.children.length, 1);
assert(env.resizeObservers.every(observer => observer.targets.size === 0));
assert(env.mutationObservers.every(observer => observer.targets.size === 0));
root.emit('scroll'); env.resize(); assert.equal(env.frames.size, 0);
globalThis.document = previousDocument;
console.log('PASS real inventory: 240 items -> 20 mounted on 390x844; <=8 new cards/frame; native SVG reuse, counts, grouping, fast scroll, pins, filtering, Tab, close/resume, resize and dispose');
