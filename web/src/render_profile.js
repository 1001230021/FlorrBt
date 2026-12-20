// Only scene backing stores use this profile; DOM/CSS resolution stays native.
export function getRenderProfile(environment = globalThis) {
  const nav = environment.navigator || {};
  const win = environment.window || environment;
  const desktop = /Windows|CrOS|X11/i.test(nav.userAgent || "");
  const mobile = nav.userAgentData?.mobile === true ||
    /Android|iPhone|iPad|iPod|Mobile/i.test(nav.userAgent || "") ||
    (/Mac/i.test(nav.platform || "") && nav.maxTouchPoints > 1) ||
    (!desktop && nav.userAgentData?.mobile !== false &&
      !!win.matchMedia?.("(pointer: coarse)")?.matches &&
      Math.min(win.screen?.width || win.innerWidth || Infinity,
        win.screen?.height || win.innerHeight || Infinity) <= 1024);
  const lowMemory = mobile && Number.isFinite(nav.deviceMemory) &&
    nav.deviceMemory > 0 && nav.deviceMemory <= 4;
  return Object.freeze({
    mobile,
    lowMemory,
    initialAutoDpr: mobile ? (lowMemory ? 1.25 : 1.5) : Infinity,
    maxAutoDpr: mobile ? (lowMemory ? 1.5 : 2) : Infinity,
    rasterBudgetBytes: (mobile ? (lowMemory ? 24 : 40) : 192) * 1024 * 1024,
    maxCanvasPixels: mobile ? (lowMemory ? 2 : 4) * 1024 * 1024 : 16 * 1024 * 1024,
    maxCanvasDimension: mobile ? 4096 : 8192,
    sourceTextureSize: mobile ? 256 : 1024,
  });
}

// Keep the classification stable across rotation, keyboard and browser resizes.
export const renderProfile = getRenderProfile();
