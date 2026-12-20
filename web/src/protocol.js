import { t } from "./i18n.js";
import { PETAL_IDS, RARITY_IDS, PETAL_NAMES, MOB_NAMES, RARITY_NAMES } from "./generated_ids.js";
import { appVersionMajor, appVersionMinor, appVersionPatch } from "./version.js";

const textEncoder = new TextEncoder();
const textDecoder = new TextDecoder();

export const NETWORK_PETAL_TYPE_OFFSET = 100;
export const NETWORK_DROP_ENTITY_TYPE = 91;
export const NETWORK_DROP_TYPE_OFFSET = NETWORK_DROP_ENTITY_TYPE;
export const NETWORK_TRAP_PROJECTILE_ENTITY_TYPE = 93;
export const NETWORK_BLOOD_SACRIFICE_ENTITY_TYPE = 94;
export const NETWORK_DANDELION_MISSILE_ENTITY_TYPE = 95;
export const NETWORK_POLLEN_ENTITY_TYPE = 96;
export const NETWORK_SPIDER_WEB_ENTITY_TYPE = 97;
export const NETWORK_MISSILE_ENTITY_TYPE = 98;
export const NETWORK_PORTAL_ENTITY_TYPE = 99;
export const NETWORK_CHAIN_ENTITY_TYPE = 92;
export const MAX_CHAT_MESSAGE_SIZE = 180;
export const NET_COORD_SCALE = 64;
export const NET_RELATIVE_COORD_SCALE = 1;
export const NET_RADIUS_SCALE = 1;
export const NET_ANGLE_SCALE = 1000;
export const NET_PERCENT_SCALE = 255;
export const NET_SLOT_SIZE_SCALE = 65535;
export const NET_HALLUCINATION_PARAM_SCALE = 1024;
export const FULL_SNAPSHOT_BASE_ID = 0xffffffff;
const UINT32_SEQUENCE_HALF_RANGE = 0x80000000;

export function uint32SequenceDistance(value, previous) {
  return ((value >>> 0) - (previous >>> 0)) >>> 0;
}

export function isNewerUint32Sequence(value, previous) {
  const distance = uint32SequenceDistance(value, previous);
  return distance !== 0 && distance < UINT32_SEQUENCE_HALF_RANGE;
}

export function sameEntityIncarnation(a, b) {
  return !!a && !!b && a.entityId === b.entityId && a.entityType === b.entityType &&
    a.entityGeneration === b.entityGeneration;
}

const ENTITY_SNAPSHOT_FULL = 0;
const ENTITY_SNAPSHOT_COMPACT = 1;
const ENTITY_SNAPSHOT_COMPACT_STATES = 2;
const ENTITY_SNAPSHOT_FULL_STATES = 3;
const ENTITY_SNAPSHOT_FULL_PRESENTATION = 4;
const ENTITY_SNAPSHOT_FULL_RUNTIME = 5;
const ENTITY_SNAPSHOT_FULL_SEGMENT = 6;
const ENTITY_SNAPSHOT_PALLID = 0x80;

export const WorldPlane = Object.freeze({ Material: 0, Pallid: 1 });
export const DetachmentPhase = Object.freeze({ Stable: 0, Collapsing: 1, Converted: 2 });

export const ChatFlag = Object.freeze({
  Global: 0,
  Local: 1,
  Server: 2,
  Whisper: 3,
  Squad: 4,
});

export const ServerType = Object.freeze({
  Welcome: 0x00,
  Snapshot: 0x01,
  AuthResult: 0x02,
  OwnerState: 0x10,
  Inventory: 0x11,
  Chat: 0x12,
  Environment: 0x14,
  CodexFull: 0x15,
  CodexDelta: 0x16,
  CodexLoot: 0x17,
  LightningChain: 0x18,
  TerrainDelta: 0x19,
  TerrainWallRemove: 0x1a,
  CombatFeedback: 0x1b,
  DebugTicket: 0x1c,
  SkillResult: 0x1d,
  EconomyResult: 0x1e,
  PartyState: 0x1f,
  ClientFeatures: 0x20,
  AccountLinks: 0x21,
  MobInfo: 0x22,
  RoomConfigSchema: 0x23,
  RoomConfigState: 0x24,
  RoomConfigResult: 0x25,
  DetachmentField: 0x26,
});

export const SkillResultCode = Object.freeze({
  Success: 0,
  NoControlledMob: 1,
  NoSkills: 2,
  InvalidIndex: 3,
  Unavailable: 4,
});

export const PetalSlotCopyState = Object.freeze({
  Alive: 0,
  Loading: 1,
});

export const PetalSlotVisualType = Object.freeze({
  None: 0,
  Angle: 1,
  Size: 2,
  Counter: 3,
  CounterFloat: 4,
  Variant: 5,
});

export const AuthMode = Object.freeze({
  Login: 0,
  Register: 1,
  RequestRegistrationCode: 2,
  RequestBindingCode: 3,
  ConfirmBinding: 4,
  AccountLogin: 5,
  AccountRegister: 6,
  EnterGame: 7,
  ReturnToMenu: 8,
  SelectGarden: 9,
});

export const AuthResultCode = Object.freeze({
  Failed: 0,
  Authenticated: 1,
  EmailBindingRequired: 2,
  VerificationCodeSending: 3,
  VerificationCodeSent: 4,
  EmailBound: 5,
  ReturnedToMenu: 6,
});

export const EmailPolicy = Object.freeze({
  Disabled: 0,
  Optional: 1,
  Required: 2,
});

export const PetalNames = PETAL_NAMES;

export const MobNames = MOB_NAMES;

export const RarityNames = RARITY_NAMES;

export const RarityColors = [
  [0, 0, 0, 0, 0, 0],
  [111, 211, 96, 75, 193, 164],
  [255, 230, 93, 34, 240, 164],
  [68, 72, 200, 159, 131, 126],
  [134, 31, 222, 182, 181, 119],
  [219, 31, 31, 0, 180, 118],
  [31, 219, 222, 121, 181, 119],
  [225, 38, 103, 226, 182, 124],
  [40, 240, 153, 103, 209, 132],
  [238, 238, 238, 160, 0, 224],
  [53, 53, 53, 160, 0, 50],
  [110, 110, 110, 0, 0, 103],
  [218, 218, 218, 170, 170, 170],
];

export function rarityColor(rarity, alpha = 1) {
  const color = RarityColors[rarity] || RarityColors[0];
  return `rgba(${color[0]}, ${color[1]}, ${color[2]}, ${alpha})`;
}

export function translationSlug(name) {
  return String(name || "")
    .replace(/([a-z0-9])([A-Z])/g, "$1_$2")
    .replace(/[^A-Za-z0-9]+/g, "_")
    .replace(/^_+|_+$/g, "")
    .toLowerCase();
}

export function petalTypeName(type, rarity = 0) {
  if (type === PETAL_IDS.fragment && rarity === RARITY_IDS.unique)
    return t("entities.petals.mjolnir", {}, { defaultValue: "Mjölnir" });
  const fallback = PetalNames[type] || "Petal" + type;
  return t("entities.petals." + translationSlug(fallback), {}, {
    defaultValue: fallback,
  });
}

export function mobTypeName(type) {
  const fallback = MobNames[type] || "Mob" + type;
  return t("entities.mobs." + translationSlug(fallback), {}, {
    defaultValue: fallback,
  });
}

export function rarityName(rarity) {
  const fallback = RarityNames[rarity] || "Rarity" + rarity;
  return t("entities.rarities." + translationSlug(fallback), {}, {
    defaultValue: fallback,
  });
}

export function rarityDescription(rarity) {
  return rarity === RARITY_IDS.expensive ? t("entities.expensive.description") : "";
}

export function isPetalEntity(entityType) {
  return (
    entityType >= NETWORK_PETAL_TYPE_OFFSET &&
    entityType < NETWORK_PETAL_TYPE_OFFSET + PETAL_NAMES.length
  );
}

export function isDropEntity(entityType) {
  return entityType === NETWORK_DROP_ENTITY_TYPE;
}

export function petalTypeFromEntity(entityOrType) {
  const snap = typeof entityOrType === "object" ? entityOrType : null;
  const entityType = snap ? snap.entityType : entityOrType;
  if (isDropEntity(entityType)) return Math.max(0, Number(snap?.dropPetalType ?? snap?.team) || 0);
  return entityType - NETWORK_PETAL_TYPE_OFFSET;
}

export function clamp(value, low, high) {
  return Math.max(low, Math.min(high, value));
}

export function axisToPacket(value) {
  return clamp(Math.round(clamp(value, -1, 1) * 127), -127, 127);
}

export function fitUtf8(text, maxBytes) {
  const bytes = textEncoder.encode(text);
  if (bytes.length <= maxBytes) return bytes;
  // 回退到 UTF-8 码点边界，避免截断多字节字符后出现替代符号。
  let end = maxBytes;
  while (end > 0 && (bytes[end] & 0xc0) === 0x80) end -= 1;
  return bytes.slice(0, end);
}

function readString(bytes, offset, length) {
  return textDecoder.decode(bytes.subarray(offset, offset + length));
}

export function appendBytes(a, b) {
  if (!a || a.length === 0) return b;
  if (!b || b.length === 0) return a;
  const out = new Uint8Array(a.length + b.length);
  out.set(a, 0);
  out.set(b, a.length);
  return out;
}

export function popFrame(buffer) {
  if (!buffer || buffer.length < 2) return null;
  const length = buffer[0] | (buffer[1] << 8);
  if (length <= 0) {
    return { payload: new Uint8Array(), rest: buffer.slice(2) };
  }
  if (buffer.length < 2 + length) return null;
  return {
    payload: buffer.slice(2, 2 + length),
    rest: buffer.slice(2 + length),
  };
}

class Reader {
  constructor(bytes) {
    this.bytes = bytes;
    this.view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
    this.offset = 0;
  }

  has(size) {
    return this.offset + size <= this.bytes.length;
  }

  u8() {
    if (!this.has(1)) throw new Error("packet underrun");
    return this.bytes[this.offset++];
  }

  u16() {
    if (!this.has(2)) throw new Error("packet underrun");
    const value = this.view.getUint16(this.offset, true);
    this.offset += 2;
    return value;
  }

  i16() {
    if (!this.has(2)) throw new Error("packet underrun");
    const value = this.view.getInt16(this.offset, true);
    this.offset += 2;
    return value;
  }

  rawBytes(size) {
    if (!this.has(size)) throw new Error("packet underrun");
    const value = this.bytes.subarray(this.offset, this.offset + size);
    this.offset += size;
    return value;
  }

  u32() {
    if (!this.has(4)) throw new Error("packet underrun");
    const value = this.view.getUint32(this.offset, true);
    this.offset += 4;
    return value;
  }

  u64() {
    const low = this.u32();
    const high = this.u32();
    return low + high * 0x100000000;
  }

  u64Key() {
    const low = this.u32();
    const high = this.u32();
    return high.toString(16).padStart(8, "0") + low.toString(16).padStart(8, "0");
  }

  i32() {
    if (!this.has(4)) throw new Error("packet underrun");
    const value = this.view.getInt32(this.offset, true);
    this.offset += 4;
    return value;
  }

  f32() {
    if (!this.has(4)) throw new Error("packet underrun");
    const value = this.view.getFloat32(this.offset, true);
    this.offset += 4;
    return value;
  }

  string(length) {
    if (!this.has(length)) throw new Error("packet underrun");
    const value = readString(this.bytes, this.offset, length);
    this.offset += length;
    return value;
  }
}

function parsePallidEntityTail(reader, entity) {
  const flags = reader.u8();
  const phase = (flags >> 1) & 3;
  const detachment = reader.u8() / NET_PERCENT_SCALE;
  const lockSeconds = reader.u16() / 10;
  const deferredDelta = flags & 8 ? reader.f32() : 0;
  if (!Number.isFinite(deferredDelta)) throw new Error("invalid detachment debt");
  if ((flags & 0xf0) || phase > DetachmentPhase.Converted ||
      ((lockSeconds || deferredDelta) && !(entity.flags & (1 << 3))))
    throw new Error("invalid Pallid state");
  entity.pallid = { plane: flags & 1, phase, detachment, lockSeconds, deferredDelta };
}

function parseEntity(reader, origin = null) {
  const entity = {};
  const encodedFormat = reader.u8();
  const withPallid = (encodedFormat & ENTITY_SNAPSHOT_PALLID) !== 0;
  const format = encodedFormat & ~ENTITY_SNAPSHOT_PALLID;
  if (
    format === ENTITY_SNAPSHOT_COMPACT ||
    format === ENTITY_SNAPSHOT_COMPACT_STATES
  ) {
    if (!origin) throw new Error("compact entity without origin");
    entity.entityId = reader.u32();
    entity.entityGeneration = reader.u64Key();
    entity.entityType = reader.u8();
    entity.team = reader.u8();
    entity.dropPetalType = isDropEntity(entity.entityType) ? entity.team : 0;
    entity.pos = {
      x: origin.x + reader.i16() / NET_RELATIVE_COORD_SCALE,
      y: origin.y + reader.i16() / NET_RELATIVE_COORD_SCALE,
    };
    entity.radius = reader.u16() / NET_RADIUS_SCALE;
    entity.hpPercent = reader.u8() / NET_PERCENT_SCALE;
    entity.shieldPercent = reader.u8() / NET_PERCENT_SCALE;
    entity.flags = reader.u16();
    entity.angle = reader.i16() / NET_ANGLE_SCALE;
    entity.rarity = reader.u8();
    entity.mana = 0;
    entity.maxMana = 0;
    entity.name = "";
    entity.primarySlots = [];
    entity.states = [];
    if (format === ENTITY_SNAPSHOT_COMPACT_STATES) {
      const stateCount = reader.u8();
      for (let i = 0; i < stateCount; i += 1) {
        entity.states.push({
          type: reader.u8(),
          rarity: reader.u8(),
          value: reader.u8(),
        });
      }
    }
    entity.hallucinations = [];
    if (withPallid) parsePallidEntityTail(reader, entity);
    return entity;
  }
  if (
    format !== ENTITY_SNAPSHOT_FULL &&
    format !== ENTITY_SNAPSHOT_FULL_STATES &&
    format !== ENTITY_SNAPSHOT_FULL_PRESENTATION &&
    format !== ENTITY_SNAPSHOT_FULL_RUNTIME &&
    format !== ENTITY_SNAPSHOT_FULL_SEGMENT
  )
    throw new Error("unknown entity snapshot format");

  entity.entityId = reader.u32();
  entity.entityGeneration = reader.u64Key();
  entity.entityType = reader.u8();
  entity.team = reader.u8();
  entity.dropPetalType = isDropEntity(entity.entityType) ? entity.team : 0;
  entity.pos = {
    x: reader.i32() / NET_COORD_SCALE,
    y: reader.i32() / NET_COORD_SCALE,
  };
  entity.radius = reader.u16() / NET_RADIUS_SCALE;
  entity.hpPercent = reader.u8() / NET_PERCENT_SCALE;
  entity.shieldPercent = reader.u8() / NET_PERCENT_SCALE;
  entity.flags = reader.u16();
  entity.angle = reader.i16() / NET_ANGLE_SCALE;
  entity.rarity = reader.u8();
  if ((entity.flags & (1 << 3)) !== 0) {
    entity.mana = reader.f32();
    entity.maxMana = reader.f32();
  } else {
    entity.mana = 0;
    entity.maxMana = 0;
  }
  const nameLength = reader.u8();
  entity.name = reader.string(nameLength);
  const primarySlotCount = reader.u8();
  entity.primarySlots = [];
  for (let i = 0; i < primarySlotCount; i += 1) {
    const slot = {
      petalType: reader.u8(),
      rarity: reader.u8(),
      visualType: reader.u8(),
      copies: [],
    };
    if (
      slot.visualType !== PetalSlotVisualType.None &&
      slot.visualType !== PetalSlotVisualType.Angle &&
      slot.visualType !== PetalSlotVisualType.Size &&
      slot.visualType !== PetalSlotVisualType.Counter &&
      slot.visualType !== PetalSlotVisualType.CounterFloat &&
      slot.visualType !== PetalSlotVisualType.Variant
    )
      throw new Error("unknown petal slot visual type");
    const copyCount = reader.u8();
    for (let copy = 0; copy < copyCount; copy += 1) {
      const copySnap = {
        state: reader.u8(),
        progress: reader.u8() / NET_PERCENT_SCALE,
        visual: null,
      };
      if (slot.visualType === PetalSlotVisualType.Angle)
        copySnap.visual = reader.i16() / NET_ANGLE_SCALE;
      else if (slot.visualType === PetalSlotVisualType.Size)
        copySnap.visual = reader.u16() / NET_SLOT_SIZE_SCALE;
      else if (slot.visualType === PetalSlotVisualType.Counter || slot.visualType === PetalSlotVisualType.Variant)
        copySnap.visual = reader.u16();
      else if (slot.visualType === PetalSlotVisualType.CounterFloat) {
        copySnap.visual = reader.f32();
        if (!Number.isFinite(copySnap.visual) || copySnap.visual < 0) throw new Error("invalid petal counter");
      }
      copySnap.motionX = reader.i16() / 32;
      copySnap.motionY = reader.i16() / 32;
      copySnap.motionVx = reader.i16() / 2;
      copySnap.motionVy = reader.i16() / 2;
      copySnap.motionAx = reader.i16() / 0.25;
      copySnap.motionAy = reader.i16() / 0.25;
      copySnap.residualX = reader.i16() / 32;
      copySnap.residualY = reader.i16() / 32;
      copySnap.residualVx = reader.i16() / 2;
      copySnap.residualVy = reader.i16() / 2;
      copySnap.hurtFlashMs = reader.u8() * 10;
      copySnap.hurtFlashSequence = reader.u16();
      slot.copies.push(copySnap);
    }
    entity.primarySlots.push(slot);
  }
  const stateCount = reader.u8();
  entity.states = [];
  for (let i = 0; i < stateCount; i += 1) {
    entity.states.push({
      type: reader.u8(),
      rarity: reader.u8(),
      value: format >= ENTITY_SNAPSHOT_FULL_STATES ? reader.u8() : 0,
    });
  }
  entity.hallucinations = [];
  if (format >= ENTITY_SNAPSHOT_FULL_STATES) {
    const hallucinationCount = reader.u8();
    for (let i = 0; i < hallucinationCount; i += 1) {
      const parameters = [];
      for (let parameter = 0; parameter < 6; parameter += 1)
        parameters.push(reader.i16() / NET_HALLUCINATION_PARAM_SCALE);
      entity.hallucinations.push(parameters);
    }
  }
  if (format >= ENTITY_SNAPSHOT_FULL_PRESENTATION) {
    entity.presentation = {
      action: reader.u8(), variant: reader.u8(), sequence: reader.u16(),
      elapsed: reader.u16() / 1000, duration: reader.u16() / 1000,
      aimAngle: reader.i16() / NET_ANGLE_SCALE,
    };
  }
  const extraFlags = format === ENTITY_SNAPSHOT_FULL_SEGMENT ? reader.u8() : 0;
  if (extraFlags & ~1) throw new Error('invalid segment flags');
  if (format === ENTITY_SNAPSHOT_FULL_RUNTIME || (extraFlags & 1)) {
    entity.runtimeValue = reader.f32();
    if (!Number.isFinite(entity.runtimeValue) || entity.runtimeValue < 0) throw new Error("invalid entity runtime value");
  }
  if (format === ENTITY_SNAPSHOT_FULL_SEGMENT) {
    entity.segment = {rootId:reader.u32(),rootGeneration:reader.u64Key(),index:reader.u16()};
    if (entity.segment.rootGeneration === '0000000000000000' || !entity.segment.index || entity.segment.rootId === entity.entityId)
      throw new Error('invalid segment identity');
  }
  if (withPallid) parsePallidEntityTail(reader, entity);
  return entity;
}

export function parseServerMessage(payload) {
  try {
    const reader = new Reader(payload);
    const type = reader.u8();
    const msg = { type };

    if (type === ServerType.DebugTicket) {
      if (payload.length !== 65) throw new Error("Invalid debug ticket length");
      msg.ticket = reader.string(64);
      if (!/^[a-f0-9]{64}$/.test(msg.ticket)) throw new Error("Invalid debug ticket");
      return msg;
    }

    if (type === ServerType.SkillResult) {
      if (payload.length !== 4) throw new Error("Invalid skill result length");
      msg.resultCode = reader.u8();
      msg.skillIndex = reader.u8();
      msg.skillCount = reader.u8();
      if (msg.resultCode < SkillResultCode.Success || msg.resultCode > SkillResultCode.Unavailable)
        throw new Error("Invalid skill result code");
      return msg;
    }

    if (type === ServerType.ClientFeatures || type === ServerType.AccountLinks || type === ServerType.MobInfo ||
        type === ServerType.RoomConfigSchema || type === ServerType.RoomConfigState ||
        type === ServerType.RoomConfigResult) {
      const size = reader.u16();
      if (!size || size > 16384 || payload.length !== size + 3) throw new Error("Invalid service state length");
      const data = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(payload.subarray(3)));
      if (!data || typeof data !== 'object' || Array.isArray(data)) throw new Error('Invalid service state');
      return { type, data };
    }
    if (type === ServerType.CombatFeedback) {
      const count = reader.u8();
      if (count > 64 || !reader.has(count * 29)) throw new Error("invalid combat feedback length");
      msg.hits = [];
      for (let i = 0; i < count; i++) {
        const hit = { targetId: reader.u32(), targetGeneration: reader.u64Key(), pos: { x: reader.i32() / NET_COORD_SCALE, y: reader.i32() / NET_COORD_SCALE },
          radius: reader.u16() / NET_RADIUS_SCALE, amount: reader.f32(), kind: reader.u8(), sourceType: reader.u8(), sourceRarity: reader.u8() };
        if (!Number.isFinite(hit.amount) || hit.amount < 0 || hit.kind > 3) throw new Error("invalid combat damage");
        msg.hits.push(hit);
      }
      return msg;
    }

    if (type === ServerType.DetachmentField) {
      msg.worldId = reader.u32();
      msg.worldGeneration = reader.u64Key();
      msg.plane = reader.u8();
      msg.sequence = reader.u32();
      msg.cellSize = reader.u16();
      msg.background = reader.u8();
      const flags = reader.u8();
      const count = reader.u16();
      const relative = (flags & 8) !== 0;
      const invalidEmptyBatch = count === 0 && !(flags & 2 && flags & 4);
      if (msg.worldGeneration === "0000000000000000" || msg.plane > 1 ||
          msg.cellSize < 32 || msg.cellSize > 256 || (flags & ~15) || count > 64 ||
          (!msg.sequence && !(flags & 1)) ||
          invalidEmptyBatch ||
          payload.length !== 24 + count * (relative ? 516 : 260))
        throw new Error("invalid detachment field header");
      msg.baseline = (flags & 1) !== 0;
      msg.batchBegin = (flags & 2) !== 0;
      msg.batchEnd = (flags & 4) !== 0;
      msg.chunks = [];
      const keys = new Set();
      for (let i = 0; i < count; i++) {
        const chunkX = reader.i16(), chunkY = reader.i16();
        const key = `${chunkX},${chunkY}`;
        if (keys.has(key)) throw new Error("duplicate detachment field chunk");
        keys.add(key);
        let values;
        if (relative) {
          values = new Int16Array(256);
          for (let cell = 0; cell < values.length; cell++) {
            const value = reader.i16();
            if (value === -32768) throw new Error("invalid detachment field relative concentration");
            values[cell] = value;
          }
        } else {
          values = reader.rawBytes(256);
        }
        msg.chunks.push({ chunkX, chunkY, values });
      }
      return msg;
    }

    if (type === ServerType.Welcome) {
      msg.playerId = reader.u32();
      msg.playerSessionGeneration = reader.u64Key();
      msg.ownerEntityId = reader.u32();
      msg.tickRate = reader.u8();
      msg.worldId = reader.u32();
      msg.worldGeneration = reader.u64Key();
      msg.mapName = reader.string(reader.u8());
      msg.weatherEnabled = reader.u8() !== 0;
      if (reader.has(1)) return { type: 0xff };
      return msg;
    }

    if (type === ServerType.Snapshot) {
      msg.snapshotId = reader.u32();
      msg.baseSnapshotId = reader.u32();
      msg.serverTick = reader.u64();
      msg.ownerEntityId = reader.u32();
      msg.viewRadius = reader.i32() / NET_COORD_SCALE;
      const count = reader.u16();
      const removedCount = reader.u16();
      msg.entities = [];
      let origin = null;
      for (let i = 0; i < count; i += 1) {
        const entity = parseEntity(reader, origin);
        if (!origin) origin = entity.pos;
        msg.entities.push(entity);
      }
      msg.removedEntityIds = [];
      for (let i = 0; i < removedCount; i += 1) {
        msg.removedEntityIds.push(reader.u32());
      }
      msg.weatherIntensity = [
        reader.u8(),
        reader.u8(),
        reader.u8(),
        reader.u8(),
      ];
      msg.windDirection = reader.u8();
      msg.windSpeed = reader.u8();
      return msg;
    }

    if (type === ServerType.AuthResult) {
      msg.resultCode = reader.u8();
      msg.success =
        msg.resultCode === AuthResultCode.Authenticated ||
        msg.resultCode === AuthResultCode.EmailBound;
      msg.message = reader.string(reader.u8());
      msg.emailPolicy = reader.has(1) ? reader.u8() : EmailPolicy.Disabled;
      msg.emailBound = reader.has(1) ? reader.u8() !== 0 : false;
      if (reader.has(1)) {
        const deviceSize = reader.u8(), tokenSize = reader.u8();
        msg.recoveryExpiresAt = reader.u64();
        if ((deviceSize && deviceSize !== 32) || (tokenSize && tokenSize !== 64)) throw new Error("invalid recovery credential size");
        msg.recoveryDeviceId = reader.string(deviceSize);
        msg.recoveryToken = reader.string(tokenSize);
      }
      return msg;
    }

    if (type === ServerType.OwnerState) {
      msg.level = reader.u8();
      msg.flags = reader.u8();
      const primaryCount = reader.u8();
      const secondaryCount = reader.u8();
      const slotBytes = (primaryCount + secondaryCount) * 2;
      if (reader.has(2 + slotBytes)) {
        msg.expProgress = clamp(reader.u16() / 10000, 0, 1);
      } else {
        msg.expProgress = 0;
      }
      msg.ownerSlots = [];
      msg.secondarySlots = [];
      for (let i = 0; i < primaryCount; i += 1) {
        msg.ownerSlots.push({ petalType: reader.u8(), rarity: reader.u8() });
      }
      for (let i = 0; i < secondaryCount; i += 1) {
        msg.secondarySlots.push({
          petalType: reader.u8(),
          rarity: reader.u8(),
        });
      }
      msg.talentPoints = 0;
      msg.talents = [];
      if (reader.has(3)) {
        msg.talentPoints = reader.u16();
        const talentCount = reader.u8();
        for (let i = 0; i < talentCount; i += 1) {
          msg.talents.push({
            id: reader.u16(),
            rarity: reader.u8(),
            rank: reader.u8(),
          });
        }
      }
      return msg;
    }

    if (type === ServerType.Inventory) {
      const count = reader.u16();
      msg.inventory = [];
      for (let i = 0; i < count; i += 1) {
        msg.inventory.push({
          petalType: reader.u8(),
          rarity: reader.u8(),
          count: reader.u32(),
        });
      }
      msg.inventoryRevision = reader.u64Key();
      msg.inventoryLastRequest = reader.u64Key();
      const scopeLength = reader.u8(), actorLength = reader.u8();
      msg.inventoryScope = reader.string(scopeLength);
      msg.actorScope = reader.string(actorLength);
      return msg;
    }

    if (type === ServerType.Chat) {
      msg.chat = {};
      msg.chat.flag = reader.u8();
      msg.chat.playerId = reader.u32();
      msg.chat.sessionGeneration = reader.u64Key();
      msg.chat.time = reader.u32();
      const nameLength = reader.u8();
      const messageLength = reader.u8();
      msg.chat.playerName = reader.string(nameLength);
      msg.chat.message = reader.string(messageLength);
      return msg;
    }

    if (type === ServerType.PartyState) {
      msg.leaderId = reader.u32();
      msg.leaderGeneration = reader.u64Key();
      const count = reader.u8();
      if (count > 64) return { type: 0xff };
      msg.members = [];
      const ids = new Set();
      for (let i = 0; i < count; ++i) {
        const playerId = reader.u32(), sessionGeneration = reader.u64Key(), flags = reader.u8();
        const worldId = reader.u32(), worldGeneration = reader.u64Key();
        const entityId = reader.u32(), entityGeneration = reader.u64Key();
        const name = reader.string(reader.u8());
        const hasEntity = (flags & 2) !== 0;
        if (!playerId || sessionGeneration === "0000000000000000" || sessionGeneration === "ffffffffffffffff" ||
            (worldId && worldGeneration === "0000000000000000") ||
            ids.has(playerId) || (flags & ~3) || (!hasEntity && (entityId || entityGeneration !== "0000000000000000")) ||
            (hasEntity && (worldGeneration === "0000000000000000" || entityGeneration === "0000000000000000")))
          return { type: 0xff };
        ids.add(playerId);
        msg.members.push({ playerId, sessionGeneration, connected: (flags & 1) !== 0,
          worldId, worldGeneration, hasEntity, entityId, entityGeneration, name });
      }
      if (reader.has(1) || (count && !msg.members.some(member =>
          member.playerId === msg.leaderId && member.sessionGeneration === msg.leaderGeneration)) ||
          (!count && (msg.leaderId || msg.leaderGeneration !== "0000000000000000"))) return { type: 0xff };
      return msg;
    }

    if (type === ServerType.EconomyResult) {
      msg.operation = reader.u8();
      msg.outcome = reader.u8();
      const recorded = reader.u8();
      if (recorded > 1) return { type: 0xff };
      msg.recorded = recorded !== 0;
      msg.requestId = reader.u64Key();
      msg.inventoryRevision = reader.u64Key();
      msg.inventoryScope = reader.string(reader.u8());
      if (msg.operation < 1 || msg.operation > 3 || msg.outcome > 10) return { type: 0xff };
      msg.success = reader.u8() !== 0;
      msg.petalType = reader.u8();
      msg.rarity = reader.u8();
      msg.consumed = reader.u32();
      const count = reader.u16();
      msg.items = [];
      for (let i = 0; i < count; i += 1) {
        msg.items.push({
          petalType: reader.u8(),
          rarity: reader.u8(),
          count: reader.u32(),
        });
      }
      return msg;
    }

    if (type === ServerType.Environment) {
      if (payload.length !== 25) return { type: 0xff };
      msg.anchorServerTick = reader.u64();
      msg.timeOfDay = reader.u16() / 0xffff;
      msg.dayDurationSeconds = reader.f32();
      msg.fixedDtSeconds = reader.f32();
      msg.weatherIntensity = [
        reader.u8(),
        reader.u8(),
        reader.u8(),
        reader.u8(),
      ];
      msg.windDirection = reader.u8();
      msg.windSpeed = reader.u8();
      return msg;
    }

    if (type === ServerType.CodexFull) {
      const count = reader.u16();
      msg.codexEntries = [];
      for (let i = 0; i < count; i += 1) {
        msg.codexEntries.push({
          mobType: reader.u8(),
          rarity: reader.u8(),
          count: reader.u32(),
        });
      }
      return msg;
    }

    if (type === ServerType.CodexDelta) {
      const count = reader.u8();
      msg.codexDeltaEntries = [];
      for (let i = 0; i < count; i += 1) {
        msg.codexDeltaEntries.push({
          mobType: reader.u8(),
          rarity: reader.u8(),
          count: reader.u32(),
        });
      }
      return msg;
    }

    if (type === ServerType.CodexLoot) {
      const count = reader.u16();
      msg.codexLootEntries = [];
      for (let i = 0; i < count; i += 1) {
        msg.codexLootEntries.push({
          mobType: reader.u8(),
          mobRarity: reader.u8(),
          petalType: reader.u8(),
          dropRarity: reader.u8(),
          dropRate: reader.u16() / 10000,
        });
      }
      return msg;
    }

    if (type === ServerType.LightningChain) {
      const count = reader.u8();
      msg.lightningPoints = [];
      for (let i = 0; i < count; i += 1) {
        msg.lightningPoints.push({
          x: reader.i32() / NET_COORD_SCALE,
          y: reader.i32() / NET_COORD_SCALE,
        });
      }
      msg.lightningStyle = reader.has(1) ? reader.u8() : 0;
      return msg;
    }

    if (type === ServerType.TerrainDelta) {
      msg.terrainLayer = reader.u8();
      msg.terrainRow = reader.u16();
      msg.terrainCol = reader.u16();
      msg.terrainGid = reader.u32();
      return msg;
    }

    if (type === ServerType.TerrainWallRemove) {
      msg.wallRemoveMin = {
        x: reader.i32() / NET_COORD_SCALE,
        y: reader.i32() / NET_COORD_SCALE,
      };
      msg.wallRemoveMax = {
        x: reader.i32() / NET_COORD_SCALE,
        y: reader.i32() / NET_COORD_SCALE,
      };
      return msg;
    }

    return { type: 0xff };
  } catch (error) {
    return { type: 0xff, error };
  }
}

export function packVersion() {
  return new Uint8Array([0xfb, appVersionMajor, appVersionMinor, appVersionPatch]);
}

export function packAuth({
  mode = AuthMode.Login,
  name = "",
  password = "",
  email = "",
  code = "",
  invitationCode = "",
  recoveryDeviceId = "",
  recoveryToken = "",
} = {}) {
  const nameBytes = fitUtf8(name, 32);
  const passwordBytes = fitUtf8(password, 64);
  const emailBytes = fitUtf8(email, 254);
  const registration = mode === AuthMode.Register || mode === AuthMode.AccountRegister;
  if (registration && invitationCode && !/^[A-Za-z0-9]{6}$/.test(invitationCode)) return null;
  // Registration invitations share the existing code slot with email binding.
  const codeBytes = fitUtf8(registration ? invitationCode : code, 32);
  if ((recoveryDeviceId && !/^[a-f0-9]{32}$/.test(recoveryDeviceId)) ||
      (recoveryToken && !/^[a-f0-9]{64}$/.test(recoveryToken))) return null;
  const deviceBytes = textEncoder.encode(recoveryDeviceId), tokenBytes = textEncoder.encode(recoveryToken);
  if (nameBytes.length === 0) return null;
  const out = new Uint8Array(
    8 + deviceBytes.length + tokenBytes.length +
      nameBytes.length +
      passwordBytes.length +
      emailBytes.length +
      codeBytes.length,
  );
  let offset = 0;
  out[offset++] = 0xf0;
  out[offset++] = mode;
  out[offset++] = nameBytes.length;
  out[offset++] = passwordBytes.length;
  out[offset++] = emailBytes.length;
  out[offset++] = codeBytes.length;
  out[offset++] = deviceBytes.length;
  out[offset++] = tokenBytes.length;
  out.set(nameBytes, offset);
  offset += nameBytes.length;
  out.set(passwordBytes, offset);
  offset += passwordBytes.length;
  out.set(emailBytes, offset);
  offset += emailBytes.length;
  out.set(codeBytes, offset);
  offset += codeBytes.length;
  out.set(deviceBytes, offset); offset += deviceBytes.length;
  out.set(tokenBytes, offset);
  return out;
}

export function packInput(moveX, moveY) {
  const out = new Uint8Array(3);
  out[0] = 0x00;
  out[1] = axisToPacket(moveX) & 0xff;
  out[2] = axisToPacket(moveY) & 0xff;
  return out;
}

export function packInputFrame(
  sequence,
  targetServerTick,
  moveX,
  moveY,
  attacking,
  defending,
  digging,
) {
  const out = new Uint8Array(16);
  const view = new DataView(out.buffer);
  const safeTick = Math.max(
    0,
    Math.min(Number.MAX_SAFE_INTEGER, Math.floor(Number(targetServerTick) || 0)),
  );

  out[0] = 0xf8;
  view.setUint32(1, sequence >>> 0, true);
  view.setUint32(5, safeTick >>> 0, true);
  view.setUint32(9, Math.floor(safeTick / 0x100000000) >>> 0, true);
  view.setInt8(13, axisToPacket(moveX));
  view.setInt8(14, axisToPacket(moveY));
  out[15] =
    (attacking ? 1 << 0 : 0) |
    (defending ? 1 << 1 : 0) |
    (digging ? 1 << 2 : 0);
  return out;
}

export function packChores(
  attacking,
  defending,
  agree = false,
  disconnect = false,
  digging = false,
) {
  let value = 0x03;
  if (attacking) value |= 1 << 2;
  if (defending) value |= 1 << 3;
  if (agree) value |= 1 << 4;
  if (disconnect) value |= 1 << 5;
  if (digging) value |= 1 << 6;
  return new Uint8Array([value]);
}

export function packSkill(skillIndex = 0) {
  const index = Math.max(0, Math.min(255, Math.floor(Number(skillIndex) || 0)));
  return new Uint8Array([0xf9, index]);
}


export function packStateRequest() {
  return new Uint8Array([0xf5]);
}

// 控制面：等待房配置请求（type 0xFD + u16 长度 + JSON）。
export function packRoomConfigRequest(payload) {
  const text = typeof payload === 'string' ? payload : JSON.stringify(payload);
  const bytes = new TextEncoder().encode(text);
  if (!bytes.length || bytes.length > 16384) return null;
  const out = new Uint8Array(3 + bytes.length);
  out[0] = 0xfd;
  out[1] = bytes.length & 0xff;
  out[2] = (bytes.length >> 8) & 0xff;
  out.set(bytes, 3);
  return out;
}

export function packMobInfoRequest(requestId, mobType, rarity) {
  if (!Number.isInteger(mobType) || mobType < 1 || mobType > 65535 ||
      !Number.isInteger(rarity) || rarity < 1 || rarity > 255) return null;
  const bytes = new Uint8Array(8);
  const view = new DataView(bytes.buffer);
  bytes[0] = 0xf6;
  view.setUint32(1, requestId >>> 0, true);
  view.setUint16(5, mobType, true);
  bytes[7] = rarity;
  return bytes;
}

export function packSnapshotAck(snapshotId = FULL_SNAPSHOT_BASE_ID) {
  const out = new Uint8Array(5);
  out[0] = 0xf7;
  new DataView(out.buffer).setUint32(1, snapshotId >>> 0, true);
  return out;
}

export function packTalentRequest(action, talents) {
  const safeTalents = (talents || [])
    .filter((talent) => talent && talent.id > 0 && talent.rarity > 0)
    .slice(0, 64);
  if (safeTalents.length === 0) return null;
  const out = new Uint8Array(3 + safeTalents.length * 4);
  const view = new DataView(out.buffer);
  out[0] = 0xf4;
  out[1] = action === "remove" || action === 2 ? 2 : 1;
  out[2] = safeTalents.length & 0xff;
  let offset = 3;
  for (const talent of safeTalents) {
    view.setUint16(offset, talent.id & 0xffff, true);
    offset += 2;
    out[offset++] = talent.rarity & 0xff;
    out[offset++] = (talent.rank || 0) & 0xff;
  }
  return out;
}

export function packChat(flag, message) {
  const messageBytes = fitUtf8(message, MAX_CHAT_MESSAGE_SIZE);
  if (messageBytes.length === 0) return null;
  const out = new Uint8Array(3 + messageBytes.length);
  out[0] = 0xf1;
  out[1] = flag & 0xff;
  out[2] = messageBytes.length;
  out.set(messageBytes, 3);
  return out;
}
