import assert from 'node:assert/strict';
import { createVirtualRows } from '../web/src/virtual_rows.js';
import { createMockDOM } from './mock_virtual_dom.mjs';

// No observers: resize events / explicit refresh still work, with no RAF poll.
const env = createMockDOM(), root = env.element();
root.className = 'codex-grid'; root.style.setProperty('--codex-columns', '3');
root.clientHeight = 0; root.clientWidth = 80; env.document.body.appendChild(root);
let created = 0;
const view = createVirtualRows({ ...env.options, ResizeObserver: null, MutationObserver: null,
  root, cacheLimit: 24, itemClass: 'codex-cell', keyOf: item => item.id,
  createGroup: () => ({ element: root, grid: root }),
  createItem(item) {
    created++;
    const element = env.element('button'); element.className = 'codex-cell'; element.dataset.id = String(item.id);
    return { element };
  },
  updateItem(record, item) { record.element.textContent = String(item.count); return true; },
});
const items = Array.from({ length: 900 }, (_, id) => ({ id, count: 1 }));
const render = values => view.render([{ key: 'all', items: values }]);
const scroll = y => { root.scrollTop = y; root.emit('scroll'); env.drain(); };
render(items); env.drain();
assert.equal(created, 0); assert.equal(env.frames.size, 0, 'unmeasurable panel cannot spin RAF');
root.clientHeight = 92; env.window.emit('resize'); env.drain();
assert.equal(created, 9); assert.equal(root.style.gridTemplateRows, 'repeat(300, 40px)');
const first = root.children[0], firstRemovals = first.removals;
first.focus();
for (let row = 10; row < 300; row += 10) {
  scroll(row * 46);
  assert(root.children.length <= 16, 'mounted nodes do not grow with visited rows');
}
assert.equal(first.removals, firstRemovals, 'cache pressure never evicts focus');
assert(first.isConnected);
// A same-key sort changes position without moving the focused node.
render([...items].reverse()); env.drain();
assert.equal(first.removals, firstRemovals);
assert.equal(first.style.gridRowStart, '300');
render(items); env.drain();
env.document.body.focus(); scroll(46 * 250); scroll(46 * 280);
scroll(0);
assert.notEqual(root.children[0], first, 'old detached records are evicted once the cache fills');
const recent = root.children[0], beforeRecent = created;
scroll(46); scroll(0);
assert.equal(root.children[0], recent); assert(created - beforeRecent <= 6, 'nearby rows reuse cached nodes');

// Keyboard navigation keeps horizontal rarity columns visible, and allows exit.
root.children[0].focus(); root.scrollLeft = 0;
env.document.activeElement.emit('keydown', { key: 'Tab' });
env.document.activeElement.emit('keydown', { key: 'Tab' });
assert.equal(env.document.activeElement.dataset.id, '2'); assert(root.scrollLeft > 0);
env.document.activeElement.emit('keydown', { key: 'Tab', shiftKey: true });
assert.equal(env.document.activeElement.dataset.id, '1');
root.children[0].focus();
assert.equal(root.children[0].emit('keydown', { key: 'Tab', shiftKey: true }).defaultPrevented, false);
env.document.body.focus();

root.style.display = 'none'; render(items); env.drain();
const hiddenCreated = created; view.refresh(); assert.equal(env.frames.size, 0);
assert.equal(created, hiddenCreated);
root.style.display = ''; view.refresh(); env.drain();
view.setVisible(false); assert.equal(env.frames.size, 0);
view.setVisible(true); env.drain();
view.dispose(); assert.equal(root.children.length, 0); assert.equal(env.frames.size, 0);
root.emit('scroll'); env.window.emit('resize'); assert.equal(env.frames.size, 0);
console.log('PASS real virtual rows: 900 identities, bounded DOM/cache, pinned reorder, 0-size recovery, observer fallback, horizontal Tab, hidden/disposed scheduling');
