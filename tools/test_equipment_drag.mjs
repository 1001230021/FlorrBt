import assert from 'node:assert/strict';
import { test } from 'node:test';
import { createEquipmentDragController } from '../web/src/equipment_drag.js';
import { createMockDOM } from './mock_virtual_dom.mjs';

function fixture(overrides = {}) {
  const env = createMockDOM(), { document, window } = env;
  const element = env.element('button'), slot = env.element('button');
  document.body.appendChild(element); document.body.appendChild(slot);
  const state = { drag: null, suppressClickUntil: 0, backpackOpen: true };
  let time = 1000, serial = 0, context = 'world:1/owner:1/scope:account', editable = true;
  const pending = new Map(), calls = { drops: [], unequips: [], clears: [], open: [], positions: [], hits: [], selections: 0 };
  const timers = {
    setTimeout(fn, delay) { const id = serial++; pending.set(id, { fn, at: time + delay }); return id; },
    clearTimeout(id) { pending.delete(id); },
  };
  function advance(ms) {
    const end = time + ms;
    while (true) {
      const entry = [...pending].sort((a, b) => a[1].at - b[1].at)[0];
      if (!entry || entry[1].at > end) break;
      time = entry[1].at; pending.delete(entry[0]); entry[1].fn();
    }
    time = end;
  }
  const controller = createEquipmentDragController({ state, window, document, timers, clock: () => time,
    canEdit: () => editable, contextKey: () => context, copyItem: item => ({ ...item }),
    makeGhost: () => env.element(), positionGhost: drag => calls.positions.push([drag.ghostX, drag.ghostY]),
    dropTarget(x, y) { calls.hits.push([x, y]); return x >= 200 ? { kind: 'primary', index: 2, element: slot } : null; },
    highlight(target, drag) { drag.targetElement?.classList.remove('drag-target'); target?.element.classList.add('drag-target'); },
    performDrop: (target, drag) => calls.drops.push({ target, item: drag.item }),
    unequipSlot: index => calls.unequips.push(index), clearSecondarySlot: index => calls.clears.push(index),
    setBackpackOpen(open) { calls.open.push(open); state.backpackOpen = open; },
    clearMobileSelection() { calls.selections++; }, ...overrides,
  });
  function event(type, values = {}) {
    return { type, pointerId: 7, pointerType: 'touch', button: 0, clientX: 100, clientY: 150,
      target: element, cancelable: true, defaultPrevented: false,
      preventDefault() { this.defaultPrevented = true; }, ...values };
  }
  const item = { petalType: 1, rarity: 3, count: 5 };
  return { ...env, state, element, slot, controller, calls, pending, advance, event, item,
    begin(type = 'touch', source = 'inventory') {
      const e = event('pointerdown', { pointerType: type });
      controller.begin(e, element, source, 1, item); return e;
    },
    context(value) { context = value; }, editable(value) { editable = value; },
    clean() {
      assert.equal(state.drag, null); assert.equal(pending.size, 0);
      assert.equal(element.hasPointerCapture(7), false);
      assert.equal(element.classList.contains('dragging'), false);
      assert.equal(slot.classList.contains('drag-target'), false);
      assert.equal(document.body.children.length, 2);
    },
  };
}

test('short touch stays a click; moving first permanently gives the gesture to native scroll', () => {
  const f = fixture();
  const down = f.begin(); f.advance(100); f.controller.finish(f.event('pointerup'));
  assert.equal(down.defaultPrevented, false); assert.equal(f.state.suppressClickUntil, 0); f.clean();
  f.begin(); const move = f.event('pointermove', { clientY: 166 }); f.controller.move(move);
  assert.equal(move.defaultPrevented, false); f.advance(1000);
  f.controller.move(f.event('pointermove', { clientX: 220 })); f.controller.finish(f.event('pointerup', { clientX: 220 }));
  assert.equal(f.calls.positions.length, 0); assert.equal(f.calls.drops.length, 0); f.clean();
  f.controller.destroy();
});

test('stationary long press positions a ghost above the finger, keeps inventory/source visible, hits final pointerup', () => {
  const f = fixture(); f.begin(); f.advance(300);
  assert.equal(f.state.drag.active, true); assert.equal(f.state.backpackOpen, true);
  assert.deepEqual(f.calls.open, []); assert.deepEqual(f.calls.positions[0], [68, 62]);
  assert.equal(f.element.classList.contains('dragging'), false);
  assert.equal(f.element.hasPointerCapture(7), true);
  f.item.rarity = 9; // The payload is a snapshot, not a live inventory-card object.
  const move = f.event('touchmove', { touches: [{}] }); f.window.emit('touchmove', move);
  const up = f.event('pointerup', { clientX: 240, clientY: 300 });
  f.controller.finish(up); f.controller.finish(up); f.controller.cancel();
  assert.equal(f.calls.drops.length, 1); assert.equal(f.calls.drops[0].item.rarity, 3);
  assert.deepEqual(f.calls.hits.at(-1), [240, 300]); assert.equal(up.defaultPrevented, true);
  assert.equal(f.calls.selections, 1); assert(f.state.suppressClickUntil > 1300); f.clean();
  const after = f.window.emit('touchmove', { target: f.element, cancelable: true, touches: [{}] });
  assert.equal(after.defaultPrevented, false, 'active-only scroll blocker must be removed');
  f.controller.destroy();
});

test('only the active touch is blocked, unrelated targets and pending touch remain native', () => {
  const f = fixture(); f.begin();
  assert.equal(f.window.emit('touchmove', { target: f.element, touches: [{}] }).defaultPrevented, false);
  f.advance(300);
  // Mock DOM does not propagate a node-targeted event to window: exercise its listener explicitly.
  const own = f.event('touchmove', { touches: [{}] }); f.window._dispatch(own, true);
  assert.equal(own.defaultPrevented, true);
  const other = f.event('touchmove', { target: f.slot, touches: [{}] }); f.window._dispatch(other, true);
  assert.equal(other.defaultPrevented, false); f.controller.cancel(); f.clean(); f.controller.destroy();
});

test('desktop preserves threshold, close/restore and release outside slots; other pointer cannot finish', () => {
  for (const source of ['primary', 'secondary', 'inventory']) {
    const f = fixture(); f.begin('mouse', source);
    f.controller.move(f.event('pointermove', { clientX: 103 })); assert.equal(f.state.drag.active, false);
    f.controller.move(f.event('pointermove', { clientX: 106 })); assert.equal(f.state.backpackOpen, false);
    assert.equal(f.element.classList.contains('dragging'), true);
    f.controller.finish(f.event('pointerup', { pointerId: 99 })); assert(f.state.drag);
    f.controller.finish(f.event('pointerup'));
    assert.deepEqual(f.calls.open, [false, true]);
    assert.equal(f.calls.unequips.length, Number(source === 'primary'));
    assert.equal(f.calls.clears.length, Number(source === 'secondary')); f.clean(); f.controller.destroy();
  }
});

test('all termination paths clear active and pending gestures without any equipment dispatch', () => {
  const endings = {
    cancel: f => f.controller.cancel(),
    pointercancel: f => f.window.emit('pointercancel', { pointerId: 7 }),
    lostcapture: f => f.element.emit('lostpointercapture', { pointerId: 7 }),
    blur: f => f.window.emit('blur'),
    hidden: f => { f.document.hidden = true; f.document.emit('visibilitychange'); },
    destroy: f => f.controller.destroy(),
    missingUp: f => f.controller.finish(),
    misroutedCancel: f => f.controller.finish(f.event('pointercancel', { clientX: 240 })),
    secondTouch: f => f.window.emit('pointerdown', { pointerType: 'touch', pointerId: 8 }),
  };
  for (const [name, end] of Object.entries(endings)) for (const active of [false, true]) {
    const f = fixture(); f.begin('touch', 'primary'); if (active) f.advance(300);
    end(f); end(f); f.advance(600); f.controller.finish(f.event('pointerup', { clientX: 240 }));
    assert.deepEqual(f.calls.drops, [], name); assert.deepEqual(f.calls.unequips, [], name);
    f.clean(); f.controller.destroy();
    assert.equal(f.controller.begin(f.event('pointerdown'), f.element, 'inventory', -1, f.item), false, name);
  }
});

test('world, owner generation, inventory scope and lost edit permission revoke even stationary gestures', () => {
  for (const value of ['world:2/owner:1/scope:account', 'world:1/owner:2/scope:account', 'world:1/owner:1/scope:sandbox']) {
    for (const active of [false, true]) {
      const f = fixture(); f.begin(); if (active) f.advance(300);
      f.context(value); f.advance(50); f.clean();
      f.controller.finish(f.event('pointerup', { clientX: 240 })); assert.equal(f.calls.drops.length, 0); f.controller.destroy();
    }
  }
  for (const action of ['move', 'finish', 'timer']) {
    const f = fixture(); f.begin('mouse', 'primary'); f.controller.move(f.event('pointermove', { clientX: 110 }));
    f.editable(false);
    if (action === 'timer') f.advance(50);
    else f.controller[action](f.event(action === 'finish' ? 'pointerup' : 'pointermove', { clientX: 240 }));
    assert.equal(f.calls.drops.length, 0); assert.deepEqual(f.calls.open, [false]); f.clean(); f.controller.destroy();
  }
});

test('reentrant/throwing dispatch cannot double drop or leave timers/capture/highlights', () => {
  const f = fixture({ performDrop() { f.controller.finish(f.event('pointerup', { clientX: 250 })); throw new Error('dispatch failed'); } });
  f.begin(); f.advance(300);
  assert.throws(() => f.controller.finish(f.event('pointerup', { clientX: 240 })), /dispatch failed/);
  f.clean(); f.controller.destroy();
});

test('external click suppression is never shortened; disconnected source and unpreventable native scroll cancel', () => {
  const f = fixture(); f.state.suppressClickUntil = 10000; f.begin(); f.advance(300); f.controller.cancel();
  assert.equal(f.state.suppressClickUntil, 10000); f.clean();
  f.begin(); f.advance(300);
  const scroll = f.event('touchmove', { cancelable: false, touches: [{}] }); f.window._dispatch(scroll, true);
  f.clean(); assert.equal(f.calls.drops.length, 0);
  f.begin(); f.element.remove(); f.advance(50);
  assert.equal(f.state.drag, null); assert.equal(f.pending.size, 0); f.controller.destroy();
});

test('cancelled long press stays suppressed when its finger releases much later, without holding a timer or DOM pin', () => {
  const f = fixture(); f.begin(); f.advance(300); f.controller.cancel(); f.clean();
  f.advance(1500); f.controller.finish(f.event('pointerup'));
  assert(f.state.suppressClickUntil > 2800); assert.equal(f.calls.drops.length, 0); f.clean(); f.controller.destroy();
});
