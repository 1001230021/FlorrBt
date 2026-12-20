export const deathPresentation = Object.freeze({
  entryMs: 450,
  shade: 0.25,
  flowerRadius: 37.5,
  flowerTilt: -0.2,
  orbitX: 67.5,
  orbitY: 40.5,
  orbitPhase: 1,
});

export function deathOverlayPose(elapsedMs, height, reducedMotion = false) {
  const t = reducedMotion ? 1 : Math.min(1, Math.max(0, Number(elapsedMs) || 0) / deathPresentation.entryMs);
  const remaining = (1 - t) ** 3;
  // Keep the title clear of the HUD and preserve the world and portrait poses.
  return { offset: remaining ? -Math.min(48, Math.max(0, height) * .08) * remaining : 0,
    shade: deathPresentation.shade * (1 - remaining), opacity: Math.min(1, t * 2) };
}
