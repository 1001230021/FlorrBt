// 等待房配置面板：按服务端 schema 生成控件，草稿在点击“应用”时一次提交。
// 扁平字段按 groups 渲染；集合字段（mob_pvp 生成表）渲染成列表 + 子编辑界面。
import { createRoomConfigMapPicker } from './room_config_map_picker.js';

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
  const mapPicker = createRoomConfigMapPicker();
  root.querySelector('.panel-close').addEventListener('click', () => hide());

  let schema = null;
  let state = null;
  let controls = [];
  let baseline = new Map();
  // 集合草稿：path → 条目数组；基线保存规范 JSON 便于比较是否有改动。
  let collections = [];
  let drafts = new Map();
  let collectionBaseline = new Map();
  let editing = null;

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
    editing = null;
  }

  function toggle() {
    if (root.classList.contains('open')) hide();
    else show();
  }

  const isReadOnly = () => !state?.canEdit || state?.started;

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
      select.value = String(value ?? '');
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
    applyButton.disabled = isReadOnly();
    setStatus('');
  }

  function fieldValue(path) {
    return String(state?.values?.[path]?.effective ?? '');
  }

  function parseEntries(path) {
    try {
      const value = JSON.parse(fieldValue(path) || '[]');
      return Array.isArray(value) ? value : [];
    } catch {
      return [];
    }
  }

  function collectionFields(collection) {
    // 玩家名单是动态数据：选项来自 state.players，而不是缓存的 schema。
    return (collection.fields || []).map(field => {
      if (field.source !== 'players') return field;
      return { ...field, options: [{ value: '', label: '默认AI' }, ...(state?.players || []).map(name => ({ value: name, label: name }))] };
    });
  }

  function summary(collection, entry) {
    const template = String(collection.itemLabel || '{mob}');
    return template
      .replace('{player|默认AI}', entry.player || '默认AI')
      .replace('{player}', entry.player || '默认AI')
      .replace('{mob}', entry.mob || '')
      .replace('{rarity}', entry.rarity || '')
      .replace('{team}', Number(entry.team) === 0 ? 'DM' : `T${entry.team}`);
  }

  function collectChanges() {
    const changes = [];
    for (const field of controls) {
      const value = field.read();
      if (value !== baseline.get(field.path)) changes.push({ path: field.path, value });
    }
    for (const collection of collections) {
      const draft = drafts.get(collection.path) || [];
      const text = JSON.stringify(draft);
      if (text !== collectionBaseline.get(collection.path)) changes.push({ path: collection.path, value: text });
    }
    return changes;
  }

  function renderCollectionList(collection) {
    const draft = drafts.get(collection.path) || [];
    const section = document.createElement('div');
    section.className = 'room-config-collection';
    section.dataset.path = collection.path;
    const head = document.createElement('div');
    head.className = 'room-config-collection-head';
    const title = document.createElement('span');
    title.className = 'room-config-group-title';
    title.textContent = collection.label || collection.path;
    const add = document.createElement('button');
    add.type = 'button';
    add.className = 'room-config-add';
    add.textContent = '添加';
    add.disabled = isReadOnly() || draft.length >= Number(collection.maxItems || 32);
    add.addEventListener('click', () => {
      const fields = collectionFields(collection);
      const defaults = {};
      for (const field of fields) {
        // 数值字段直接给数字，避免整表提交时把 "0" 当成字符串。
        defaults[field.name] = field.type === 'int' || field.type === 'float'
          ? Number(field.options?.[0]?.value ?? 0)
          : (field.options?.[0]?.value ?? '');
      }
      const teamField = collection.fields?.find(field => field.name === 'team');
      if (teamField) defaults.team = Number(teamField.min ?? 0);
      draft.push(defaults);
      drafts.set(collection.path, draft);
      renderMain();
      markDirty();
    });
    head.append(title, add);
    section.appendChild(head);
    if (!draft.length) {
      const empty = document.createElement('div');
      empty.className = 'room-config-empty';
      empty.textContent = '没有条目；开局时按生物总数随机生成';
      section.appendChild(empty);
    }
    draft.forEach((entry, index) => {
      const row = document.createElement('div');
      row.className = 'room-config-entry';
      const text = document.createElement('span');
      text.className = 'room-config-entry-summary';
      text.textContent = summary(collection, entry);
      const edit = document.createElement('button');
      edit.type = 'button';
      edit.className = 'room-config-entry-edit';
      edit.textContent = '编辑';
      edit.addEventListener('click', () => renderItemEditor(collection, index));
      const remove = document.createElement('button');
      remove.type = 'button';
      remove.className = 'room-config-entry-remove';
      remove.textContent = '删除';
      remove.disabled = isReadOnly();
      remove.addEventListener('click', () => {
        draft.splice(index, 1);
        drafts.set(collection.path, draft);
        renderMain();
        markDirty();
      });
      row.append(text, edit, remove);
      section.appendChild(row);
    });
    body.appendChild(section);
  }

  function renderItemEditor(collection, index) {
    const draft = drafts.get(collection.path) || [];
    const entry = draft[index];
    if (!entry) return;
    editing = { path: collection.path, index };
    body.textContent = '';
    const head = document.createElement('div');
    head.className = 'room-config-item-head';
    const back = document.createElement('button');
    back.type = 'button';
    back.className = 'room-config-back';
    back.textContent = '← 返回';
    back.addEventListener('click', () => {
      readers.forEach(read => read());
      editing = null;
      renderMain();
    });
    const title = document.createElement('span');
    title.className = 'room-config-item-title';
    title.textContent = `${collection.label || collection.path} #${index + 1}`;
    head.append(back, title);
    body.appendChild(head);

    const readers = [];
    for (const field of collectionFields(collection)) {
      const row = document.createElement('label');
      row.className = 'room-config-row';
      row.dataset.field = field.name;
      const label = document.createElement('span');
      label.className = 'room-config-label';
      label.textContent = field.label || field.name;
      const control = controlFor(field, entry[field.name], isReadOnly());
      row.append(label, control.wrap);
      body.appendChild(row);
      readers.push(() => {
        const value = control.read();
        entry[field.name] = field.type === 'int' || field.type === 'float' ? Number(value) : value;
      });
    }

    // 坐标可以直接填数值，也可以在目标地图缩略图上点选。
    const pick = document.createElement('button');
    pick.type = 'button';
    pick.className = 'room-config-pick';
    pick.textContent = '在地图上选点';
    pick.disabled = isReadOnly();
    pick.addEventListener('click', async () => {
      readers.forEach(read => read());
      const picked = await mapPicker.open({
        mapPath: fieldValue('room.map'),
        x: Number(entry.x) || 0,
        y: Number(entry.y) || 0,
      });
      if (!picked) return;
      entry.x = Math.round(picked.x * 10) / 10;
      entry.y = Math.round(picked.y * 10) / 10;
      renderItemEditor(collection, index);
    });
    body.appendChild(pick);

    applyButton.disabled = isReadOnly();
    setStatus('');
  }

  function renderMain() {
    body.textContent = '';
    controls = [];
    if (!schema || !state) {
      applyButton.disabled = true;
      setStatus('当前世界没有可配置项');
      return;
    }
    const readOnly = isReadOnly();
    const groups = new Map((schema.groups || []).map(group => [group.id, group]));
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
    for (const collection of collections) renderCollectionList(collection);
    applyButton.disabled = readOnly;
    setStatus(readOnly ? (state.started ? '房间已开局，配置只读' : '没有修改权限') : '');
  }

  function render(nextSchema, nextState) {
    schema = nextSchema;
    state = nextState;
    editing = null;
    baseline = new Map();
    collections = [...(schema?.collections || [])];
    drafts = new Map();
    collectionBaseline = new Map();
    for (const collection of collections) {
      const entries = parseEntries(collection.path);
      draftCopy(collection.path, entries);
      collectionBaseline.set(collection.path, JSON.stringify(entries));
    }
    renderMain();
  }

  // 深拷贝：草稿修改不能影响上次收到的权威值。
  function draftCopy(path, entries) {
    drafts.set(path, entries.map(entry => ({ ...entry })));
  }

  function setResult(result) {
    if (!result) return;
    for (const row of body.querySelectorAll('.room-config-row')) row.classList.remove('error');
    for (const section of body.querySelectorAll('.room-config-collection')) section.classList.remove('error');
    if (result.accepted) {
      setStatus('已保存');
      return;
    }
    const first = result.errors?.[0];
    if (first?.path) {
      body.querySelector(`[data-path="${CSS.escape(first.path)}"]`)?.classList.add('error');
      body.querySelector(`[data-group="${CSS.escape(first.path)}"]`)?.classList.add('error');
    }
    setStatus(first?.message || '保存失败', true);
  }

  applyButton.addEventListener('click', () => {
    if (isReadOnly()) return;
    if (editing) {
      // 子编辑界面的“应用”先回到列表，把当前输入写回草稿。
      const collection = collections.find(item => item.path === editing.path);
      body.querySelector('.room-config-back')?.click();
      if (!collection) return;
    }
    const changes = collectChanges();
    if (changes.length === 0) { setStatus('没有修改'); return; }
    if (onApply?.(changes)) setStatus('提交中…');
    else setStatus('无法提交', true);
  });

  return { element: root, show, hide, toggle, render, setResult, setStatus, isOpen: () => !root.classList.contains('hidden') };
}
