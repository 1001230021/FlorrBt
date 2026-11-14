// 客户端通讯命令注册表镜像（与 src/Shared/command_ids.h 保持一致）。
// 客户端指令（bind/宏）展开为这里的命令；命令再走向现有二进制编码器，
// 因此注册表本身不改变任何线上字节。
export const CommandId = Object.freeze({
  inputFrame: 1,
  chatSay: 2,
  skillUse: 3,
  talentAllocate: 4,
  economyCraft: 5,
  economyForge: 6,
  loadoutSet: 7,
  roomConfigApply: 8,
});

export const CommandShape = Object.freeze({
  Instant: 0,
  Sustained: 1,
  Transactional: 2,
});

export const CommandWire = Object.freeze({
  Binary: 0,
  ControlJson: 1,
});

export const commands = Object.freeze([
  { id: CommandId.inputFrame, name: 'input.frame', shape: CommandShape.Sustained, wire: CommandWire.Binary, packetType: 0xf8, sinceVersion: 1 },
  { id: CommandId.chatSay, name: 'chat.say', shape: CommandShape.Instant, wire: CommandWire.Binary, packetType: 0xf1, sinceVersion: 1 },
  { id: CommandId.skillUse, name: 'skill.use', shape: CommandShape.Instant, wire: CommandWire.Binary, packetType: 0xf9, sinceVersion: 1 },
  { id: CommandId.talentAllocate, name: 'talent.allocate', shape: CommandShape.Instant, wire: CommandWire.Binary, packetType: 0xf4, sinceVersion: 1 },
  { id: CommandId.economyCraft, name: 'economy.craft', shape: CommandShape.Transactional, wire: CommandWire.Binary, packetType: 0xfa, sinceVersion: 1 },
  { id: CommandId.economyForge, name: 'economy.forge', shape: CommandShape.Transactional, wire: CommandWire.Binary, packetType: 0xfa, sinceVersion: 1 },
  { id: CommandId.loadoutSet, name: 'loadout.set', shape: CommandShape.Transactional, wire: CommandWire.Binary, packetType: 0xfa, sinceVersion: 1 },
  { id: CommandId.roomConfigApply, name: 'room_config.apply', shape: CommandShape.Transactional, wire: CommandWire.ControlJson, packetType: 0xfd, sinceVersion: 0 },
]);

const byName = new Map(commands.map(spec => [spec.name, spec]));
const byId = new Map(commands.map(spec => [spec.id, spec]));

export function findCommand(name) {
  return byName.get(name) ?? null;
}

export function commandById(id) {
  return byId.get(id) ?? null;
}

export function coreCommandHash(specs = commands) {
  let hash = 2166136261 >>> 0;
  const mix = byte => {
    hash = (hash ^ (byte & 0xff)) >>> 0;
    hash = Math.imul(hash, 16777619) >>> 0;
  };
  for (const spec of specs) {
    if (spec.sinceVersion === 0) continue;
    mix(spec.id & 0xff);
    mix((spec.id >> 8) & 0xff);
    mix(spec.shape);
    mix(spec.packetType);
    for (let index = 0; index < spec.name.length; index += 1) mix(spec.name.charCodeAt(index));
    mix(0);
  }
  return hash >>> 0;
}
