export function renderMobStats(container, result, t, document = globalThis.document) {
  container.replaceChildren();
  const note = (key, className = 'codex-stats-note') => {
    const line = document.createElement('div'); line.className = className;
    line.textContent = t(`codex.stats.${key}`); container.appendChild(line);
  };
  if (result.status !== 'ready') { note(result.status === 'loading' ? 'loading' : 'unavailable'); return; }
  const s = result.stats;
  const number = value => Math.abs(value) >= 1e9 ? value.toExponential(3) : String(Number(value.toFixed(2)));
  const range = (value, maximum) => maximum > value ? `${number(value)}–${number(maximum)}` : number(value);
  const rows = [
    ['health', range(s.health, s.healthMax)], ['damage', number(s.damage)], ['armor', number(s.armor)],
    ['radius', range(s.radius, s.radiusMax), 'units'],
    ['mass', s.mass >= 3e38 ? t('codex.stats.immovable') : number(s.mass)],
    ['horizon', number(s.horizon), 'units'], ['speed', number(s.speed), 'unitsPerSecond'],
    ['acceleration', number(s.acceleration), 'unitsPerSecondSquared'],
    ['turnSpeed', number(s.turnSpeed * 180 / Math.PI), 'degreesPerSecond'],
  ];
  if (s.pickupRange > 0) rows.push(['pickupRange', number(s.pickupRange), 'units']);
  if (s.detectionMultiplier !== 1) rows.push(['detectionMultiplier', `×${number(s.detectionMultiplier)}`]);
  if (s.extraHits !== 0) rows.push(['extraHits', number(s.extraHits)]);
  if (s.segments > 0) rows.push(['segments', number(s.segments)]);
  for (const [key, value, unit] of rows) {
    const row = document.createElement('div'); row.className = 'petal-info-row';
    const label = document.createElement('span'); label.className = 'petal-info-label'; label.textContent = t(`codex.stats.${key}`);
    const text = document.createElement('span'); text.className = 'petal-info-value';
    text.textContent = unit ? `${value} ${t(`codex.stats.${unit}`)}` : value;
    row.appendChild(label); row.appendChild(text); container.appendChild(row);
  }
  note('baseline');
  if (s.healthMax > s.health || s.radiusMax > s.radius) note('randomSize');
}
