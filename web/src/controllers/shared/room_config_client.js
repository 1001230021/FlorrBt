// 配置消息更新权威基线；面板维护独立草稿，查询不需要编辑权限。
import { packRoomConfigRequest } from '../../protocol.js';

export function createRoomConfigClient({ send, onUpdate, timeoutMs = 8000 } = {}) {
  let schema = null;
  let state = null;
  let lastResult = null;
  let counter = 0;
  let loading = false;
  let error = '';
  let timer = null;
  const pending = new Map();

  const emit = () => {
    onUpdate?.({ schema, state, lastResult, loading, error, pending: pending.size > 0 });
  };
  const clearTimer = () => { clearTimeout(timer); timer = null; };
  const ready = () => !!schema && !!state && schema.revision === state.revision;
  const validRevision = value => Number.isInteger(value) && value >= 0 && value <= 0xffffffff;
  function armTimeout() {
    clearTimer();
    timer = setTimeout(() => {
      loading = false;
      lastResult = null;
      error = pending.size ? '尚未收到保存确认，请刷新状态；不要重复提交。' : '未收到完整房间配置，请重试。';
      emit();
    }, timeoutMs);
    timer.unref?.();
  }

  function handle(kind, data) {
    if (!data || typeof data !== 'object' || data.v !== 1) return false;
    if (kind === 'schema') {
      const validFields = fields => Array.isArray(fields) && fields.every(field => field &&
        typeof (field.path ?? field.name) === 'string' &&
        (field.options === undefined || Array.isArray(field.options)));
      if (!validRevision(data.revision) || !validFields(data.fields) || !Array.isArray(data.groups) ||
          (data.collections !== undefined && (!Array.isArray(data.collections) ||
            !data.collections.every(collection => collection && typeof collection.path === 'string' && validFields(collection.fields))))) {
        loading = false;
        lastResult = null;
        error = '房间配置格式不完整，请更新服务端后重试。';
        emit();
        return false;
      }
      schema = data;
    } else if (kind === 'state') {
      if (!validRevision(data.revision) || !data.values || typeof data.values !== 'object' || Array.isArray(data.values)) return false;
      state = data;
      lastResult = null;
    } else if (kind === 'result') {
      if (!pending.has(String(data.requestId ?? ''))) return false;
      lastResult = data;
      pending.delete(String(data.requestId ?? ''));
      error = '';
      clearTimer();
      emit();
      return true;
    } else return false;
    if (ready()) {
      loading = false;
      error = '';
      if (!pending.size) clearTimer();
    }
    emit();
    return true;
  }

  function request() {
    if (loading) return false;
    const packet = packRoomConfigRequest({ v: 1, action: 'query' });
    if (!send?.(packet)) { error = '连接不可用，无法读取房间配置。'; emit(); return false; }
    loading = true;
    lastResult = null;
    error = '';
    armTimeout();
    emit();
    return true;
  }

  function apply(changes) {
    if (!ready() || pending.size || !Array.isArray(changes) || changes.length === 0) return false;
    if (state.started || state.canEdit !== true) return false;
    counter = (counter + 1) >>> 0;
    const requestId = `${Date.now().toString(36)}${counter.toString(36)}`;
    const packet = packRoomConfigRequest({
      v: 1,
      requestId,
      expectedRevision: state.revision,
      changes,
    });
    if (!packet || !send || !send(packet)) return false;
    pending.set(requestId, changes);
    lastResult = null;
    error = '';
    armTimeout();
    emit();
    return true;
  }

  function reset() {
    clearTimer();
    schema = null;
    state = null;
    lastResult = null;
    pending.clear();
    loading = false;
    error = '';
    emit();
  }

  return {
    handle,
    apply,
    request,
    reset,
    get schema() { return schema; },
    get state() { return state; },
    get lastResult() { return lastResult; },
    get hasPending() { return pending.size > 0; },
  };
}
