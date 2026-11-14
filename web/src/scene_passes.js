import {
  isDropEntity,
  isPetalEntity,
  petalTypeFromEntity,
} from "./protocol.js";
import { state } from "./app_context.js";
import { MOB_IDS } from './generated_ids.js';
import {
  bloodSacrificeEffectType,
  chainEntityType,
  dandelionMissileType,
  entityHasState,
  entityVisualVariantFromFlags,
  fireflyLarvaType,
  hornetMissileType,
  petalTrapperType,
  spiderWebZoneType,
  stateDigging,
} from "./game_ids.js";

export function createSceneRenderPasses() {
  return {
    ground: [],
    underlay: [],
    world: [],
    petals: [],
    overlays: [],
    bosses: [],
    owner: null,
  };
}

export function collectSceneRenderPasses({
  scale,
  isEntityInRenderView,
  isBoss,
  passes = createSceneRenderPasses(),
}) {
  passes.ground.length = passes.underlay.length = passes.world.length = 0;
  passes.petals.length = passes.overlays.length = passes.bosses.length = 0;
  passes.owner = null;
  const owner = state.entities.get(state.ownerEntityId) || null;

  for (const entity of state.entities.values()) {
    const snap = entity.snapshot;
    if (!snap || !isEntityInRenderView(entity, scale)) continue;
    if (snap.entityId === state.ownerEntityId) {
      if (entityHasState(snap, stateDigging)) passes.ground.push(entity);
      else passes.owner = entity;
      continue;
    }

    if (isDropEntity(snap.entityType) || entityHasState(snap, stateDigging)) {
      // 掉落卡片固定在地形层，淡出和旋转不因实体 ID 排序越过生物。
      passes.ground.push(entity);
    } else if (snap.entityType === chainEntityType) {
      passes.underlay.push(entity);
    } else if (
      snap.entityType === spiderWebZoneType ||
      snap.entityType === bloodSacrificeEffectType
    ) {
      passes.ground.push(entity);
    } else if (snap.entityType===hornetMissileType && (snap.flags&1024) && snap.presentation?.variant===1) {
      passes.overlays.push(entity);
    } else if (isHornetMissileLayerEntity(snap)) {
      passes.underlay.push(entity);
    } else if (isMountedPetalLayerEntity(snap)) {
      passes.underlay.push(entity);
    } else if (isPetalEntity(snap.entityType)) {
      passes.petals.push(entity);
    } else {
      passes.world.push(entity);
      if (isBoss?.(snap)) passes.bosses.push(entity);
    }
  }

  orderConnectedSegmentsBackToFront(passes.world);

  if (
    owner &&
    !passes.owner &&
    !passes.ground.includes(owner) &&
    isEntityInRenderView(owner, scale)
  )
    passes.owner = owner;

  return passes;
}

const connectedSegmentTypes = new Set([fireflyLarvaType, MOB_IDS.centipede, MOB_IDS.evil_centipede,
  MOB_IDS.desert_centipede, MOB_IDS.hel_centipede, MOB_IDS.leech]);
function orderConnectedSegmentsBackToFront(entities) {
  const ordered = [];
  for (let index = 0; index < entities.length; index += 1) {
    const entity = entities[index];
    if (!connectedSegmentTypes.has(entity?.snapshot?.entityType)) continue;
    ordered.push({
      entity,
      originalOrder: ordered.length,
      depth: entityVisualVariantFromFlags(entity.snapshot.flags),
    });
  }
  if (ordered.length < 2) return;

  ordered.sort(
    (left, right) =>
      right.depth - left.depth || left.originalOrder - right.originalOrder,
  );
  let orderedIndex = 0;
  for (let index = 0; index < entities.length; index += 1) {
    if (!connectedSegmentTypes.has(entities[index]?.snapshot?.entityType)) continue;
    entities[index] = ordered[orderedIndex++].entity;
  }
}

function isMountedPetalLayerEntity(snap) {
  return (
    snap &&
    isPetalEntity(snap.entityType) &&
    petalTypeFromEntity(snap.entityType) === petalTrapperType
  );
}

function isHornetMissileLayerEntity(snap) {
  return (
    snap &&
    !isPetalEntity(snap.entityType) &&
    !isDropEntity(snap.entityType) &&
    (snap.entityType === hornetMissileType ||
      snap.entityType === dandelionMissileType)
  );
}
