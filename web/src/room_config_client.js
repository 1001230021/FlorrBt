// 等待房配置客户端：保存 schema/state，提交改动并匹配回执。
import { packRoomConfigRequest } from './protocol.js';

export function createRoomConfigClient({ send, onUpdate } = {}) {
  let schema = null;
  let state = null;
  let lastResult = null;
  let counter = 0;
  const pending = new Map();

  const emit = () => {
    if (onUpdate) onUpdate({ schema, state, lastResult });
  };

  function handle(kind, data) {
    if (!data || typeof data !== 'object') return;
    if (kind === 'schema') {
      schema = data;
      emit();
      return;
    }
    if (kind === 'state') {
      state = data;
      lastResult = null;
      emit();
      return;
    }
    if (kind === 'result') {
      lastResult = data;
      pending.delete(String(data.requestId ?? ''));
      emit();
    }
  }

  function apply(changes) {
    if (!schema || !state || !Array.isArray(changes) || changes.length === 0) return false;
    if (state.started || state.canEdit === false) return false;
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
    return true;
  }

  function reset() {
    schema = null;
    state = null;
    lastResult = null;
    pending.clear();
    emit();
  }

  return {
    handle,
    apply,
    reset,
    get schema() { return schema; },
    get state() { return state; },
    get lastResult() { return lastResult; },
    get hasPending() { return pending.size > 0; },
  };
}
