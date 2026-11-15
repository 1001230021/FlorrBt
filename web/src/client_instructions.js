// 客户端指令：本地展开，不直接上线；可绑定按键或从聊天输入执行。
// 支持 say / bind / ui.open / room.set / room.apply。
const STORAGE_KEY = 'fbt.bindings.v1';

function tokenize(text) {
  const parts = [];
  let current = '';
  let quoted = false;
  for (const ch of text) {
    if (ch === '"') { quoted = !quoted; continue; }
    if (/\s/.test(ch) && !quoted) {
      if (current) { parts.push(current); current = ''; }
      continue;
    }
    current += ch;
  }
  if (current) parts.push(current);
  return parts;
}

export function createClientInstructions({ sendChat, roomConfig, openPanel } = {}) {
  let bindings = {};
  try {
    const raw = localStorage.getItem(STORAGE_KEY);
    if (raw) bindings = JSON.parse(raw) || {};
  } catch { bindings = {}; }

  const save = () => {
    try { localStorage.setItem(STORAGE_KEY, JSON.stringify(bindings)); } catch { /* 存储不可用时保持内存绑定 */ }
  };

  function execute(text) {
    const parts = tokenize(String(text || '').trim());
    if (parts.length === 0) return { ok: false, error: 'empty instruction' };
    let name = parts[0].toLowerCase();
    if (name.startsWith('/')) name = name.slice(1);
    if (name === 'room' && (parts[1] || '').toLowerCase() === 'set') {
      const assignment = parts.slice(2).join(' ');
      const split = assignment.indexOf('=');
      if (split <= 0) return { ok: false, error: '用法：room set <路径>=<值>' };
      const path = assignment.slice(0, split).trim();
      const value = assignment.slice(split + 1);
      const sent = roomConfig?.apply([{ path, value }]);
      return sent ? { ok: true } : { ok: false, error: '无法提交（只读或未连接）' };
    }
    if (name === 'say') {
      const message = parts.slice(1).join(' ');
      if (!message) return { ok: false, error: 'say 需要文本' };
      sendChat?.(message);
      return { ok: true };
    }
    if (name === 'bind') {
      if (parts.length < 3) return { ok: false, error: '用法：bind <键> <指令…>' };
      const key = parts[1].toLowerCase();
      bindings[key] = parts.slice(2).join(' ');
      save();
      return { ok: true, key, instruction: bindings[key] };
    }
    if (name === 'unbind') {
      if (parts.length < 2) return { ok: false, error: '用法：unbind <键>' };
      delete bindings[parts[1].toLowerCase()];
      save();
      return { ok: true };
    }
    if (name === 'ui.open' || name === 'ui') {
      const panel = (parts[1] || '').toLowerCase();
      if (!panel) return { ok: false, error: '用法：ui.open <面板>' };
      const handled = openPanel?.(panel);
      return handled ? { ok: true } : { ok: false, error: `未知面板：${panel}` };
    }
    if (name === 'room.set') {
      const assignment = parts.slice(1).join(' ');
      const split = assignment.indexOf('=');
      if (split <= 0) return { ok: false, error: '用法：room.set <路径>=<值>' };
      const path = assignment.slice(0, split).trim();
      const value = assignment.slice(split + 1);
      const sent = roomConfig?.apply([{ path, value }]);
      return sent ? { ok: true } : { ok: false, error: '无法提交（只读或未连接）' };
    }
    if (name === 'room.apply' || name === 'room') {
      // 面板入口同样走特征清单，未声明时与按钮一样不可用。
      const handled = openPanel?.('room_config');
      return handled ? { ok: true } : { ok: false, error: '房间设置不可用' };
    }
    return { ok: false, error: `未知指令：${parts[0]}` };
  }

  function handleKey(event, { typing = false, dead = false } = {}) {
    if (!event || typing || dead) return false;
    if (event.repeat || event.ctrlKey || event.altKey || event.metaKey) return false;
    const key = String(event.key || '').toLowerCase();
    const instruction = bindings[key];
    if (!instruction) return false;
    event.preventDefault();
    event.stopPropagation?.();
    const result = execute(instruction);
    if (!result.ok) console.warn('Client instruction failed:', result.error);
    return true;
  }

  return {
    execute,
    handleKey,
    getBindings: () => ({ ...bindings }),
    isBound: key => !!bindings[String(key).toLowerCase()],
  };
}

// 聊天里以这些前缀开头的文本交给客户端指令层，不发往服务器。
export function clientInstructionPrefix(message) {
  const text = String(message || '').trimStart().toLowerCase();
  return text.startsWith('/bind ') || text.startsWith('/unbind ') ||
    text.startsWith('/ui ') || text.startsWith('/room set ') || text === '/room apply';
}
