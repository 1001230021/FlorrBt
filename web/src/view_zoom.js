import { clientRuntimeConfig } from "./client_config.js";

// 25～100 是缩放行程；最近端固定为世界半径，不随触角和被控制生物的视野变化。
export function radiusForViewZoom(viewRadius, percent) {
  if (!Number.isFinite(viewRadius) || viewRadius <= 0) return 0;
  const { viewZoomMinRadius, viewZoomMinPercent, viewZoomMaxPercent } = clientRuntimeConfig;
  const minimum = Math.min(viewRadius, viewZoomMinRadius);
  const fraction = Math.max(0, Math.min(1,
    ((Number.isFinite(percent) ? percent : viewZoomMaxPercent) - viewZoomMinPercent) /
      (viewZoomMaxPercent - viewZoomMinPercent)));
  return minimum + (viewRadius - minimum) * fraction;
}

export function viewZoomForRadius(viewRadius, radius) {
  const { viewZoomMinRadius, viewZoomMinPercent, viewZoomMaxPercent } = clientRuntimeConfig;
  if (!Number.isFinite(viewRadius) || viewRadius <= 0) return viewZoomMaxPercent;
  const minimum = Math.min(viewRadius, viewZoomMinRadius);
  if (!(viewRadius > minimum) || !Number.isFinite(radius)) return viewZoomMaxPercent;
  return viewZoomMinPercent + Math.max(0, Math.min(1, (radius - minimum) / (viewRadius - minimum))) *
    (viewZoomMaxPercent - viewZoomMinPercent);
}
