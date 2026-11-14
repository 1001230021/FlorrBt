// 等待房配置面板：按服务端 schema 生成控件，漂移草稿在点击“应用”时一次提交。
const REFRESH_EVENT = 'change';

export function createRoomConfigPanel({ onApply, onReset } = {}) {
  const root = document.createElement('section');
  root.className = 'game-panel room-config-panel ui hidden';
  root.setAttribute('aria-label', 'Room settings');
  root.innerHTML = `
    <div class="panel-title">
      <span>房间设置</span>
      <button class="panel-close" type="button" aria-label="关闭">×</button>
    </div>
    <div class="room-config-body"></div>
    <div class="room-config-footer">
      <span class="room-config-status" role="status"></span>
      <button class="room-config-apply" type="button">应用</button>
    </div>`;
  document.body.appendChild(root);

  const body = root.querySelector('.room-config-body');
  const status = root.querySelector('.room-config-status');
  const applyButton = root.querySelector('.room-config-apply');
  root.querySelector('.panel-close').addEventListener('click', () => hide());

  let schema = null;
  let state = null;
  let controls = [];
  let baseline = new Map();

  function setStatus(text, error = false) {
    status.textContent = text || '';
    status.classList.toggle('error', !!error);
  }

  function show() {
    root.classList.remove('hidden');
    root.classList.add('open');
    root.removeAttribute('inert');
    setStatus('');
  }

  function hide() {
    root.classList.remove('open');
    root.classList.add('hidden');
    root.setAttribute('inert', '');
  }

  function toggle() {
    if (root.classList.contains('open')) hide();
    else show();
  }

  function controlFor(field, value, disabled) {
    const wrap = document.createElement('div');
    wrap.className = 'room-config-control';
    let read = () => value;
    if (field.type === 'enum' || Array.isArray(field.options)) {
      const select = document.createElement('select');
      for (const option of field.options || []) {
        const node = document.createElement('option');
        node.value = String(option.value);
        node.textContent = String(option.label ?? option.value);
        select.appendChild(node);
      }
      select.value = String(value);
      select.disabled = disabled;
      select.addEventListener(REFRESH_EVENT, () => markDirty());
      wrap.appendChild(select);
      read = () => select.value;
    } else if (field.type === 'bool') {
      const input = document.createElement('input');
      input.type = 'checkbox';
      input.checked = value === '1' || value === 'true';
      input.disabled = disabled;
      input.addEventListener(REFRESH_EVENT, () => markDirty());
      wrap.appendChild(input);
      read = () => (input.checked ? '1' : '0');
    } else if (field.type === 'int' || field.type === 'float') {
      const number = document.createElement('input');
      number.type = 'number';
      if (Number.isFinite(Number(field.min))) number.min = String(field.min);
      if (Number.isFinite(Number(field.max))) number.max = String(field.max);
      if (Number.isFinite(Number(field.step)) && Number(field.step) > 0) number.step = String(field.step);
      number.value = String(value ?? '');
      number.disabled = disabled;
      wrap.appendChild(number);
      let range = null;
      if (field.control === 'slider' && Number.isFinite(Number(field.min)) && Number.isFinite(Number(field.max))) {
        range = document.createElement('input');
        range.type = 'range';
        range.min = String(field.min);
        range.max = String(field.max);
        range.step = String(field.step || 1);
        range.value = String(value ?? field.min);
        range.disabled = disabled;
        // 拖动只做本地预览，松手（change）才标记待提交。
        range.addEventListener('input', () => { number.value = range.value; });
        range.addEventListener(REFRESH_EVENT, () => { number.value = range.value; markDirty(); });
        number.addEventListener('input', () => { range.value = number.value; });
        wrap.appendChild(range);
      }
      number.addEventListener(REFRESH_EVENT, () => {
        if (range) range.value = number.value;
        markDirty();
      });
      wrap.prepend(number);
      read = () => number.value;
    } else {
      const input = document.createElement('input');
      input.type = 'text';
      input.value = String(value ?? '');
      input.disabled = disabled;
      input.addEventListener(REFRESH_EVENT, () => markDirty());
      wrap.appendChild(input);
      read = () => input.value;
    }
    return { wrap, read };
  }

  function markDirty() {
    applyButton.disabled = !state?.canEdit || state?.started;
    setStatus('');
  }

  function collectChanges() {
    const changes = [];
    for (const field of controls) {
      const value = field.read();
      if (value !== baseline.get(field.path)) changes.push({ path: field.path, value });
    }
    return changes;
  }

  function render(nextSchema, nextState) {
    schema = nextSchema;
    state = nextState;
    body.textContent = '';
    controls = [];
    baseline = new Map();
    if (!schema || !state) {
      applyButton.disabled = true;
      setStatus('当前世界没有可配置项');
      return;
    }
    const readOnly = !state.canEdit || state.started;
    const groups = new Map((schema.groups || []).map((group) => [group.id, group]));
    const fields = [...(schema.fields || [])].sort((a, b) => (Number(a.order) || 0) - (Number(b.order) || 0));
    let currentGroup = null;
    let currentHost = null;
    for (const field of fields) {
      const value = state.values?.[field.path]?.effective ?? field.default ?? '';
      baseline.set(field.path, String(value));
      if (field.group !== currentGroup) {
        currentGroup = field.group;
        const section = document.createElement('div');
        section.className = 'room-config-group';
        section.dataset.group = field.group || '';
        const title = document.createElement('div');
        title.className = 'room-config-group-title';
        title.textContent = groups.get(field.group)?.label || field.group || '设置';
        section.appendChild(title);
        body.appendChild(section);
        currentHost = section;
      }
      const host = currentHost;
      const row = document.createElement('label');
      row.className = 'room-config-row';
      row.dataset.path = field.path;
      const label = document.createElement('span');
      label.className = 'room-config-label';
      label.textContent = field.label || field.path;
      if (field.description) label.title = field.description;
      const control = controlFor(field, value, readOnly);
      row.append(label, control.wrap);
      const reset = document.createElement('button');
      reset.type = 'button';
      reset.className = 'room-config-reset';
      reset.textContent = '默认';
      reset.disabled = readOnly;
      reset.addEventListener('click', () => { if (!readOnly) onReset?.([field.path]); });
      row.appendChild(reset);
      host.appendChild(row);
      controls.push({ path: field.path, read: control.read });
    }
    applyButton.disabled = readOnly;
    setStatus(readOnly ? (state.started ? '房间已开局，配置只读' : '没有修改权限') : '');
  }

  function setResult(result) {
    if (!result) return;
    for (const row of body.querySelectorAll('.room-config-row')) row.classList.remove('error');
    if (result.accepted) {
      setStatus('已保存');
      return;
    }
    const first = result.errors?.[0];
    if (first?.path) body.querySelector(`[data-path="${CSS.escape(first.path)}"]`)?.classList.add('error');
    setStatus(first?.message || '保存失败', true);
  }

  applyButton.addEventListener('click', () => {
    if (!state?.canEdit || state?.started) return;
    const changes = collectChanges();
    if (changes.length === 0) { setStatus('没有修改'); return; }
    if (onApply?.(changes)) setStatus('提交中…');
    else setStatus('无法提交', true);
  });

  return { element: root, show, hide, toggle, render, setResult, setStatus, isOpen: () => !root.classList.contains('hidden') };
}
