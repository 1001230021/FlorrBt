import { packMobInfoRequest } from './protocol.js';

export const mobStatKeys = Object.freeze(['health', 'healthMax', 'damage', 'armor', 'radius', 'radiusMax',
  'mass', 'horizon', 'speed', 'acceleration', 'turnSpeed', 'pickupRange', 'detectionMultiplier', 'extraHits', 'segments']);

// 缓存按连接清理；请求编号跨连接递增，旧回复不能改写当前卡片。
export function createMobInfoClient({ send, now = Date.now, setTimer = setTimeout, clearTimer = clearTimeout }) {
  const cache = new Map(), listeners = new Set();
  let selected = null, pending = null, timer = null, sequence = 0;
  const keyOf = (mob, rarity) => `${mob}:${rarity}`;
  const changed = () => { for (const listener of listeners) listener(); };
  const cancel = () => { if (timer !== null) clearTimer(timer); timer = null; pending = null; };
  const get = (mob, rarity) => {
    const entry = cache.get(keyOf(mob, rarity));
    return entry && entry.expires > now() ? entry : { status: 'loading' };
  };
  function store(key, value) {
    cache.delete(key); cache.set(key, value);
    while (cache.size > 96) cache.delete(cache.keys().next().value);
  }
  function request(attempt = 0) {
    timer = null;
    if (!selected) return;
    const { mob, rarity, key } = selected;
    const requestId = sequence = (sequence + 1) >>> 0;
    pending = { requestId, mob, rarity, key, attempt };
    if (!send(packMobInfoRequest(requestId, mob, rarity))) { fail(key); return; }
    timer = setTimer(() => {
      timer = null;
      if (attempt < 1) request(attempt + 1);
      else fail(key);
    }, 2500);
  }
  function fail(key) {
    cancel(); store(key, { status: 'unavailable', expires: now() + 3000 }); changed();
  }
  return {
    get,
    select(mob, rarity) {
      const key = keyOf(mob, rarity);
      if (selected?.key === key && (pending || timer !== null || get(mob, rarity).status !== 'loading')) return;
      cancel(); selected = { mob, rarity, key };
      if (get(mob, rarity).status === 'loading') timer = setTimer(request, 80);
    },
    clearSelection() { cancel(); selected = null; },
    reset() { cancel(); selected = null; cache.clear(); changed(); },
    subscribe(listener) { listeners.add(listener); return () => listeners.delete(listener); },
    accept(data) {
      if (!pending || data?.schema !== 1 || data.requestId !== pending.requestId ||
          data.mobType !== pending.mob || data.rarity !== pending.rarity) return false;
      const { key, attempt } = pending;
      if (data.reason === 'busy' && attempt < 1) {
        cancel(); timer = setTimer(() => request(attempt + 1), 200); return true;
      }
      if (data.available !== true || !data.stats || !mobStatKeys.every(key => Number.isFinite(data.stats[key]))) {
        fail(key); return false;
      }
      cancel();
      store(key, { status: 'ready', stats: Object.freeze({ ...data.stats }), expires: now() + 30000 });
      changed(); return true;
    },
  };
}
