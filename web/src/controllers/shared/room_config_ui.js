// 等待房配置面板：按服务端 schema 生成控件，草稿在点击“应用”时一次提交。
// 扁平字段按 groups 渲染；集合字段（mob_pvp 生成表）渲染成列表 + 子编辑界面。
import { createRoomConfigMapPicker } from './room_config_map_picker.js';
import { UiPanel, UiPanelManager } from '../../ui_panel.js';

const REFRESH_EVENT = 'change';

export function createRoomConfigPanel({ onApply, onRefresh, manager, state: panelState = {}, onOpen } = {}) {
  const root = document.createElement('section');
  root.id = 'roomConfigPanel';
  root.className = 'game-panel room-config-panel ui';
  root.dataset.uiMotion = 'center';
  root.setAttribute('role', 'dialog');
  root.setAttribute('aria-label', '房间设置');
  root.setAttribute('inert', '');
  root.innerHTML = `
    <div class="room-config-header">
      <span class="room-config-icon" aria-hidden="true"></span>
      <div class="room-config-heading"><strong>房间设置</strong><span>等待房 · 开局前配置</span></div>
      <button class="panel-close" type="button" aria-label="关闭">×</button>
    </div>
    <div class="room-config-toolbar"><span class="room-config-summary">等待服务器配置</span>
      <button class="room-config-refresh" type="button">刷新</button></div>
    <div class="room-config-body"></div>
    <div class="room-config-footer">
      <span class="room-config-status" role="status"></span>
      <button class="room-config-apply" type="button" disabled>应用修改</button>
    </div>`;
  document.body.appendChild(root);

  const body = root.querySelector('.room-config-body');
  const status = root.querySelector('.room-config-status');
  const applyButton = root.querySelector('.room-config-apply');
  const summaryLabel = root.querySelector('.room-config-summary');
  const mapPicker = createRoomConfigMapPicker();
  root.querySelector('.panel-close').addEventListener('click', () => hide());
  root.querySelector('.room-config-refresh').addEventListener('click', () => onRefresh?.());

  let schema = null;
  let state = null;
  let controls = [];
  let baseline = new Map();
  let scalarDraft = new Map();
  let resets = new Set();
  let sync = {};
  let schemaSignature = '';
  let stateSignature = '';
  let saveItem = null;
  // 集合草稿：path → 条目数组；基线保存规范 JSON 便于比较是否有改动。
  let collections = [];
  let drafts = new Map();
  let collectionBaseline = new Map();
  let editing = null;

  const panels = manager || new UiPanelManager();
  if (!manager) panels.bindEscape();
  panelState.roomConfigOpen = false;
  const panel = new UiPanel({ id: 'room_config', root, state: panelState, stateKey: 'roomConfigOpen',
    manager: panels,
    onOpen() { markDirty(); onOpen?.(); },
    onClose() { saveItem?.(); saveFields(); mapPicker.close(); },
    onDismiss() {
      if (!editing) return false;
      body.querySelector('.room-config-back')?.click();
      return true;
    },
  });
  panels.registerDismissable({id: 'room-config-map', root: mapPicker.element, isOpen: mapPicker.isOpen, dismiss: mapPicker.close, priority: 80});

  function setStatus(text, error = false) {
    status.textContent = text || '';
    status.classList.toggle('error', !!error);
  }

  function show() {
    return panel.setOpen(true);
  }

  function hide() {
    return panel.setOpen(false);
  }

  function toggle(force) {
    return panel.toggle(force);
  }

  const isReadOnly = () => !state?.canEdit || state?.started || !schema || schema.revision !== state.revision;
  function saveFields() {
    for (const control of controls) {
      const value = control.read();
      if (resets.has(control.path) && value !== String(schema?.fields?.find(field => field.path === control.path)?.default ?? ''))
        resets.delete(control.path);
      if (value !== baseline.get(control.path) || resets.has(control.path)) scalarDraft.set(control.path, value);
      else scalarDraft.delete(control.path);
    }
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
      if (![...select.options].some(option => option.value === String(value ?? ''))) {
        const current = document.createElement('option');
        current.value = String(value ?? ''); current.textContent = String(value || '未设置');
        select.appendChild(current);
      }
      select.value = String(value ?? '');
      select.disabled = disabled;
      select.addEventListener(REFRESH_EVENT, () => markDirty());
      wrap.appendChild(select);
      read = () => select.value;
    } else if (field.type === 'bool') {
      const input = document.createElement('input');
      input.type = 'checkbox';
      input.checked = value === '1' || value === 'true' || value === true;
      input.disabled = disabled;
      input.addEventListener(REFRESH_EVENT, () => markDirty());
      wrap.appendChild(input);
      read = () => (input.checked ? '1' : '0');
    } else if (field.type === 'int' || field.type === 'float') {
      const number = document.createElement('input');
      number.type = 'number';
      if (field.min != null && Number.isFinite(Number(field.min))) number.min = String(field.min);
      if (field.max != null && Number.isFinite(Number(field.max))) number.max = String(field.max);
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
      number.addEventListener('input', () => {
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
      input.addEventListener('input', () => markDirty());
      wrap.appendChild(input);
      read = () => input.value;
    }
    return { wrap, read };
  }

  function markDirty() {
    saveItem?.();
    saveFields();
    const count = collectChanges().length;
    applyButton.disabled = isReadOnly() || !!sync.pending || !!sync.loading || count === 0;
    applyButton.textContent = sync.pending ? '保存中…' : '应用修改';
    if (sync.error) setStatus(sync.error, true);
    else if (!schema || !state || schema.revision !== state.revision) setStatus('正在读取房间配置…');
    else if (sync.pending) setStatus('等待服务器确认…');
    else if (sync.loading) setStatus('正在刷新配置…');
    else if (isReadOnly()) setStatus(state.started ? '已开局 · 配置只读' : '仅查看 · 无修改权限');
    else setStatus(count ? `${count} 项待应用` : '修改后点击应用，所有设置一起保存');
  }

  function fieldValue(path) {
    return String(scalarDraft.get(path) ?? state?.values?.[path]?.effective ?? '');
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
    for (const [path, value] of scalarDraft) {
      if (resets.has(path)) changes.push({ path, reset: true });
      else if (value !== baseline.get(path)) changes.push({ path, value });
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
    title.textContent = `${collection.label || collection.path} · ${draft.length} / ${collection.maxItems || 32}`;
    const add = document.createElement('button');
    add.type = 'button';
    add.className = 'room-config-add';
    add.textContent = '添加';
    add.disabled = isReadOnly() || draft.length >= Number(collection.maxItems || 32);
    add.addEventListener('click', () => {
      saveFields();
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
      const number = document.createElement('span');
      number.className = 'room-config-entry-number'; number.textContent = String(index + 1).padStart(2, '0');
      row.append(number, text, edit, remove);
      section.appendChild(row);
    });
    body.appendChild(section);
  }

  function renderItemEditor(collection, index) {
    saveFields();
    controls = [];
    saveItem = null;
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
      saveItem?.();
      editing = null;
      saveItem = null;
      renderMain();
      markDirty();
    });
    const title = document.createElement('span');
    title.className = 'room-config-item-title';
    title.textContent = `${collection.label || collection.path} #${index + 1}`;
    head.append(back, title);
    body.appendChild(head);

    const readers = [];
    for (const field of collectionFields(collection)) {
      const row = document.createElement('div');
      row.className = 'room-config-row';
      row.dataset.field = field.name;
      const label = document.createElement('span');
      label.className = 'room-config-label';
      label.textContent = field.label || field.name;
      const control = controlFor(field, entry[field.name], isReadOnly());
      for (const input of control.wrap.querySelectorAll('input, select')) input.setAttribute('aria-label', label.textContent);
      row.append(label, control.wrap);
      body.appendChild(row);
      readers.push(() => {
        const value = control.read();
        entry[field.name] = field.type === 'int' || field.type === 'float' ? Number(value) : value;
      });
    }
    saveItem = () => readers.forEach(read => read());

    // 坐标可以直接填数值，也可以在目标地图缩略图上点选。
    const pick = document.createElement('button');
    pick.type = 'button';
    pick.className = 'room-config-pick';
    pick.textContent = '在地图上选点';
    pick.disabled = isReadOnly();
    pick.addEventListener('click', async () => {
      saveItem?.();
      const picked = await mapPicker.open({
        mapPath: fieldValue('room.map'),
        x: Number(entry.x) || 0,
        y: Number(entry.y) || 0,
      });
      if (!picked || !root.classList.contains('open') || !editing || editing.path !== collection.path || editing.index !== index) return;
      entry.x = Math.round(picked.x * 10) / 10;
      entry.y = Math.round(picked.y * 10) / 10;
      renderItemEditor(collection, index);
    });
    body.appendChild(pick);

    markDirty();
  }

  function renderMain() {
    saveItem = null;
    body.textContent = '';
    controls = [];
    if (!schema || !state) {
      applyButton.disabled = true;
      body.innerHTML = '<div class="room-config-placeholder"><strong>正在读取房间设置</strong><span>配置由服务器提供，连接完成后自动显示。</span></div>';
      markDirty();
      return;
    }
    if (schema.revision !== state.revision) {
      body.innerHTML = '<div class="room-config-placeholder"><strong>正在同步设置</strong><span>等待同一版本的字段与数值。</span></div>';
      markDirty();
      return;
    }
    const readOnly = isReadOnly();
    const groups = new Map((schema.groups || []).map(group => [group.id, group]));
    const fields = [...(schema.fields || [])].sort((a, b) =>
      (Number(groups.get(a.group)?.order) || 0) - (Number(groups.get(b.group)?.order) || 0) ||
      String(a.group || '').localeCompare(String(b.group || '')) || (Number(a.order) || 0) - (Number(b.order) || 0));
    let currentGroup = null;
    let currentHost = null;
    for (const field of fields) {
      const value = state.values?.[field.path]?.effective ?? field.default ?? '';
      if (field.group !== currentGroup || !currentHost) {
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
      const row = document.createElement('div');
      row.className = 'room-config-row';
      row.dataset.path = field.path;
      const label = document.createElement('span');
      label.className = 'room-config-label';
      label.textContent = field.label || field.path;
      if (field.description) {
        const description = document.createElement('small'); description.textContent = field.description;
        label.appendChild(description);
      }
      const control = controlFor(field, scalarDraft.get(field.path) ?? value, readOnly || field.writable === false);
      for (const input of control.wrap.querySelectorAll('input, select')) input.setAttribute('aria-label', field.label || field.path);
      row.append(label, control.wrap);
      const reset = document.createElement('button');
      reset.type = 'button';
      reset.className = 'room-config-reset';
      reset.textContent = '重置';
      reset.title = `恢复默认值：${field.default ?? ''}`;
      reset.disabled = readOnly || field.writable === false;
      reset.addEventListener('click', () => {
        if (readOnly) return;
        saveFields();
        scalarDraft.set(field.path, String(field.default ?? ''));
        if (field.path.startsWith('controller.')) resets.add(field.path);
        else resets.delete(field.path);
        renderMain(); markDirty();
      });
      row.appendChild(reset);
      host.appendChild(row);
      controls.push({ path: field.path, read: control.read });
    }
    for (const collection of collections) renderCollectionList(collection);
    markDirty();
  }

  function render(nextSchema, nextState, nextSync = {}) {
    sync = nextSync;
    const nextSchemaSignature = JSON.stringify(nextSchema);
    const nextStateSignature = JSON.stringify(nextState);
    if (nextSchemaSignature === schemaSignature && nextStateSignature === stateSignature) { markDirty(); return; }
    saveItem?.();
    saveFields();
    const oldCollectionBaseline = collectionBaseline;
    const oldDrafts = drafts;
    schema = nextSchema;
    state = nextState;
    schemaSignature = nextSchemaSignature;
    stateSignature = nextStateSignature;
    baseline = new Map();
    for (const field of schema?.fields || []) baseline.set(field.path, String(state?.values?.[field.path]?.effective ?? field.default ?? ''));
    for (const [path, value] of scalarDraft) {
      if (!baseline.has(path) || (value === baseline.get(path) && !resets.has(path))) scalarDraft.delete(path);
    }
    for (const path of resets) if (!baseline.has(path)) resets.delete(path);
    controls = [];
    collections = [...(schema?.collections || [])];
    drafts = new Map();
    collectionBaseline = new Map();
    for (const collection of collections) {
      const entries = parseEntries(collection.path);
      draftCopy(collection.path, entries);
      collectionBaseline.set(collection.path, JSON.stringify(entries));
      const previous = oldDrafts.get(collection.path);
      if (previous && JSON.stringify(previous) !== oldCollectionBaseline.get(collection.path)) draftCopy(collection.path, previous);
    }
    if (!schema && !state) { scalarDraft.clear(); resets.clear(); editing = null; }
    const activeCollection = collections.find(item => item.path === editing?.path);
    if (activeCollection && drafts.get(activeCollection.path)?.[editing.index]) renderItemEditor(activeCollection, editing.index);
    else { editing = null; renderMain(); }
    const mode = schema?.fields?.find(field => field.path === 'room.controller');
    const modeValue = state?.values?.['room.controller']?.effective;
    const modeName = mode?.options?.find(option => option.value === modeValue)?.label || '等待房';
    summaryLabel.textContent = schema && state ? `${modeName} · ${state.started ? '已开局' : state.canEdit ? '可编辑' : '仅查看'}` : '等待服务器配置';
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
      resets.clear();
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
    if (isReadOnly() || sync.pending) return;
    if (editing) {
      // 子编辑界面的“应用”先回到列表，把当前输入写回草稿。
      const collection = collections.find(item => item.path === editing.path);
      body.querySelector('.room-config-back')?.click();
      if (!collection) return;
    }
    saveFields();
    const changes = collectChanges();
    if (changes.length === 0) { setStatus('没有修改'); return; }
    if (onApply?.(changes)) setStatus('提交中…');
    else setStatus('无法提交', true);
  });

  renderMain();

  return { element: root, show, hide, toggle, render, setResult, setStatus, isOpen: () => panel.isOpen() };
}
