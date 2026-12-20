import { renderProfile } from "./render_profile.js";
import { onCanvasMemoryPressure } from "./canvas_memory.js";

// 地图合成与实体栅格共用按字节计量的 LRU；当帧可见项固定，空间不足时拒绝分配。
export class RasterBudget {
  constructor(limitBytes) {
    this.limitBytes = 0;
    this.bytes = 0;
    this.frame = 0;
    this.time = null;
    this.entries = new Map();
    this.setLimit(limitBytes);
  }
  setLimit(limitBytes) {
    if (!Number.isFinite(limitBytes) || limitBytes < 0)
      throw new RangeError("Raster budget must be a finite, non-negative byte count");
    this.limitBytes = Math.floor(limitBytes);
    // Preserve this frame's pins. Any remaining excess is reclaimed at beginFrame.
    return this.makeRoom(0);
  }
  beginFrame(time) {
    if (time !== this.time) {
      this.time = time;
      this.frame += 1;
      if (this.bytes > this.limitBytes) this.makeRoom(0);
    }
  }
  touch(key, pin = true) {
    const entry = this.entries.get(key);
    if (!entry) return false;
    // 同一贴图一帧可绘制数千次，已固定的项不重复调整 LRU。
    if (entry.frame === this.frame) return true;
    if (pin) entry.frame = this.frame;
    this.entries.delete(key);
    this.entries.set(key, entry);
    return true;
  }
  store(key, bytes, release) {
    if (!Number.isFinite(bytes) || !(bytes > 0) || bytes > this.limitBytes) return false;
    if (this.entries.has(key)) this.remove(key);
    if (!this.makeRoom(bytes)) return false;
    this.entries.set(key, { bytes, release, frame: -1 });
    this.bytes += bytes;
    return true;
  }
  transfer(from, to, release) {
    const entry = this.entries.get(from);
    if (!entry || this.entries.has(to)) return false;
    this.entries.delete(from);
    this.entries.set(to, {...entry, release});
    return true;
  }
  // Synchronous producers call this before allocating/drawing their canvas.
  // store still checks capacity; makeRoom is not a reservation across async yields.
  makeRoom(bytes) {
    if (!Number.isFinite(bytes) || bytes < 0 || bytes > this.limitBytes) return false;
    for (const [candidate, entry] of this.entries) {
      if (this.bytes + bytes <= this.limitBytes) break;
      if (entry.frame !== this.frame) this.remove(candidate);
    }
    return this.bytes + bytes <= this.limitBytes;
  }
  remove(key) {
    const entry = this.entries.get(key);
    if (!entry) return;
    this.entries.delete(key);
    this.bytes -= entry.bytes;
    entry.release();
  }
  clear() {
    for (const key of [...this.entries.keys()]) this.remove(key);
  }
}

export const sceneRasterBudget = new RasterBudget(renderProfile.rasterBudgetBytes);
onCanvasMemoryPressure(increased => {
  sceneRasterBudget.clear();
  if (increased) sceneRasterBudget.setLimit(Math.max(8 * 1024 * 1024, Math.floor(sceneRasterBudget.limitBytes * .75)));
});
globalThis.document?.addEventListener?.('visibilitychange', () => {
  if (document.hidden) sceneRasterBudget.clear();
});
