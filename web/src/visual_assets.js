import { requestRedraw } from "./render_invalidate.js";
import { createReferenceTexture } from "./reference_textures.js";
import { installUiGlyphs } from "./ui_glyphs.js";

const images = new Map();
const domUrls = new WeakMap();
const timeoutMs = 20000;

export function parseSvgPathEndpoints(pathData, fallback = { x: 0, y: 0 }) {
  const tokens = String(pathData || "").match(/[-+]?(?:\d+\.?\d*|\.\d+)(?:e[-+]?\d+)?|[a-z]/gi) || [];
  const parameterCounts = { M: 2, L: 2, H: 1, V: 1, C: 6, S: 4, Q: 4, T: 2, A: 7 };
  let index = 0, command = "", x = 0, y = 0;
  let start = null;
  const isCommand = token => /^[a-z]$/i.test(token);

  while (index < tokens.length) {
    if (isCommand(tokens[index])) command = tokens[index++];
    if (!command) break;

    const upper = command.toUpperCase();
    if (upper === "Z") {
      if (start) ({ x, y } = start);
      command = "";
      continue;
    }

    const count = parameterCounts[upper];
    if (!count) {
      command = "";
      continue;
    }
    if (index + count > tokens.length || tokens.slice(index, index + count).some(isCommand)) {
      command = "";
      continue;
    }

    const values = tokens.slice(index, index + count).map(Number);
    index += count;
    const relative = command === command.toLowerCase();
    const point = (px, py) => ({ x: relative ? x + px : px, y: relative ? y + py : py });

    if (upper === "M" || upper === "L" || upper === "T") ({ x, y } = point(values[0], values[1]));
    else if (upper === "H") x = relative ? x + values[0] : values[0];
    else if (upper === "V") y = relative ? y + values[0] : values[0];
    else if (upper === "C") ({ x, y } = point(values[4], values[5]));
    else if (upper === "S" || upper === "Q") ({ x, y } = point(values[2], values[3]));
    else if (upper === "A") ({ x, y } = point(values[5], values[6]));

    if (!start) start = { x, y };
    // 移动命令后的额外坐标对隐式视作直线命令。
    if (upper === "M") command = relative ? "l" : "L";
  }

  const safeFallback = {
    x: Number.isFinite(fallback?.x) ? fallback.x : 0,
    y: Number.isFinite(fallback?.y) ? fallback.y : 0,
  };
  const end = Number.isFinite(x) && Number.isFinite(y) && start ? { x, y } : { ...safeFallback };
  return { start: start || { ...safeFallback }, end };
}

function loadBitmap(src) {
  const image = new Image();
  image.decoding = "async";
  image.visualState = "loading";
  image.visualReady = new Promise(resolve => {
    let settled = false;
    const finish = ok => {
      if (settled) return;
      settled = true;
      clearTimeout(timer);
      image.onload = image.onerror = null;
      image.failed = !ok;
      image.visualState = ok ? "ready" : "failed";
      resolve(ok);
      requestRedraw();
    };
    const timer = setTimeout(() => finish(false), timeoutMs);
    image.onload = async () => {
      try { await image.decode?.(); } catch { /* Some browsers already decoded it on load. */ }
      finish(image.naturalWidth > 0);
    };
    image.onerror = () => finish(false);
    image.src = src;
  });
  return image;
}

export function loadVisualImage(src, { retry = false } = {}) {
  if (!src) return null;
  if (/\.svg(?:[?#]|$)/i.test(src)) return createReferenceTexture(src);
  const key = new URL(src, globalThis.document?.baseURI || "http://assets.local/").href;
  if (retry && images.get(key)?.failed) images.delete(key);
  if (!images.has(key)) images.set(key, loadBitmap(src));
  return images.get(key);
}

export function whenVisualReady(image) {
  if (!image || image.failed) return Promise.resolve(false);
  if (image.visualReady) return image.visualReady;
  if (image.complete && image.naturalWidth > 0) return Promise.resolve(true);
  return new Promise(resolve => {
    const finish = ok => {
      clearTimeout(timer);
      image.removeEventListener("load", onload);
      image.removeEventListener("error", onerror);
      resolve(ok);
    };
    const onload = () => finish(true), onerror = () => finish(false);
    const timer = setTimeout(onerror, timeoutMs);
    image.addEventListener("load", onload, { once: true });
    image.addEventListener("error", onerror, { once: true });
  });
}

// DOM image elements and CSS need URLs. Encode each immutable canvas only on first DOM use.
export function visualImageUrl(resource) {
  if (!resource) return "";
  if (typeof resource.toDataURL !== "function") return resource.currentSrc || resource.src || "";
  if (!domUrls.has(resource)) {
    if (resource.ensureRaster && !resource.ensureRaster()) return "";
    try {
      const url = resource.toDataURL("image/png");
      if (url === 'data:,') return "";
      domUrls.set(resource, url);
    } catch { return ""; }
  }
  return domUrls.get(resource);
}

export function assignVisualImage(target, resource) {
  if (resource && target.visualResource === resource) return;
  target.visualResource = resource;
  const assign = ok => {
    if (target.visualResource !== resource) return;
    if (ok) {
      const url = visualImageUrl(resource);
      if (url) target.src = url;
      else target.visualResource = null;
    }
    else target.remove?.();
  };
  if (resource?.visualState === "ready" || (resource?.complete && resource.naturalWidth > 0)) assign(true);
  else whenVisualReady(resource).then(assign);
}

export function installUiTextures(root) {
  installUiGlyphs(root);
  for (const name of ["settings", "mob", "quick_backpack", "quick_talent", "quick_craft", "slot_base"]) {
    const path = name === "slot_base" ? "./assets/slot_base.svg" : `./assets/ui/${name}.svg`;
    const url = visualImageUrl(createReferenceTexture(path, {width: 96, height: 96}));
    if (url) root.style.setProperty(`--texture-${name.replaceAll("_", "-")}`, `url("${url}")`);
  }
}
