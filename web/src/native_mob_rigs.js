// 路径编号来自各原始 SVG（含 defs 内路径）；不通过颜色、奇偶或大小推测肢体。
const range = (a, b) => Array.from({ length: b - a + 1 }, (_, i) => a + i);
const part = (name, paths, pivot, motion = 'leg', side = 1, phase = 0, extra = {}) =>
  ({ name, paths, pivot, motion, side, phase, ...extra });
const legs = (a, b, pivot, split, joint = false) => range(a, b).map((i, n) =>
  part(`leg-${n + 1}`, [i], pivot, 'leg', n < split ? -1 : 1,
    // 明确的左右波相位，按每侧前后顺序传播。
    [0, 2.2, 4.4, 1.1, Math.PI, 5.34, 1.26, 4.24][n], { joint }));
const rig = (anchor, bodyRadius, body, parts = [], extra = {}) =>
  ({ anchor, bodyRadius, body, parts, facing: -Math.PI * .75, ...extra });
const beetleArms = () => [part('right-mandible', [0, 1], [53.25, 45.65], 'mandible', 1),
  part('left-mandible', [2, 3], [45.65, 53.25], 'mandible', -1)];
const leaf = () => [...legs(0, 7, [60.893, 60.893], 4),
  part('left-antenna', [8], [27.2, 43.5], 'antenna', -1),
  part('right-antenna', [9], [43.5, 27.2], 'antenna', 1)];
const centipede = (hel = false) => rig([55, 55], 25.667, [6, 7], [
  part('left-leg', [4], [46, 64], 'leg', -1, 0),
  part('right-leg', [5], [64, 46], 'leg', 1, Math.PI),
  part('antennae', [8], [42, 42], 'antenna', 1),
], { segment: true, segmentRig: rig(hel ? [92.94, 92.94] : [88, 88], hel ? 33.36 : 25.667,
  [2, 3], [part('left-leg', [0], hel ? [82, 104] : [77, 98], 'leg', -1, 0),
    part('right-leg', [1], hel ? [104, 82] : [98, 77], 'leg', 1, Math.PI)]) });

export const NATIVE_MOB_RIGS = Object.freeze({
  cactus: rig([55, 55], 34, range(0, 11), [], { facing: 0, procedural: 'cactus', description: '原生刺路径固定世界尺寸，较上一轮缩小 15%，体型只增加轮廓与刺数。' }),
  centipede: { ...centipede(), description: '从本种头 SVG 拆前节和后节；每节左右足绕根交替划动，触角轻摆。' },
  evil_centipede: { ...centipede(), description: '独立提取紫色原生头身，分节锚定碰撞中心，双足交替。' },
  desert_centipede: { ...centipede(), description: '独立提取沙色原生头身，双足分根摆动，保留原生轮廓。' },
  square: rig([55, 55], 31.35, [0, 1], [], { facing: 0, spin: 'square', description: '方块刚体匀速转动，边长不呼吸。' }),
  dark_ladybug: rig([55, 55], 28, range(2, 7), [part('head', [0, 1], [46, 46], 'head', 1)],
    { description: '原生甲壳和斑点保持刚体，露出甲壳的黑头绕颈轻摆。' }),
  yellow_ladybug: rig([55, 55], 28, range(2, 7), [part('head', [0, 1], [46, 46], 'head', 1)],
    { description: '黄色甲壳与斑点不变形，黑头转颈跟随步态。' }),
  scorpion: rig([53, 53], 27, range(12, 17), [...legs(4, 11, [58.3, 58.3], 4),
    part('right-pincer', [0, 1], [57, 51], 'mandible', 1), part('left-pincer', [2, 3], [51, 57], 'mandible', -1),
    part('tail', range(18, 21), [66, 66], 'fixed', 1, 0, { z: 'over' })],
    { description: '八足独立绕根迈动，双钳攻防开合，尾节绕尾根抬转。' }),
  fire_ant_burrow: rig([55, 55], 37.5, [0, 1, 2], [],
    { facing: 0, description: '固定地穴不弹性伸缩；仅服务端潜入、出土、召唤状态控制显隐。' }),
  shell: rig([54.5, 54.5], 29, [2, 3, 4, 5, 6, 7], [part('foot', [0, 1], [60, 60], 'shell-foot', 1, 0, { z: 'over' })],
    { description: '壳与纹理固定，原图壳足绕开口根部小幅探出、收回。' }),
  starfish: rig([55, 55], 34, range(0, 18), [], { facing: 0, spin: 'starfish',
    description: '原生五臂整块刚体旋转，角速度连续积分并随实际速度增长，完整保留尖角。' }),
  digger: rig([55, 55], 30.917, [1, 2], [part('gear', [0], [55, 55], 'gear', 1)],
    { facing: 0, face: 'digger', gearSpeed: 2.2, description: '锯齿持续转动，碰撞半径匹配身体圆盘；脸不随齿轮转动。' }),
  sponge: rig([55.16, 55.16], 37.39, [0, 1, 2], [], { facing: 0,
    description: '海绵原生多孔刚体固定，不再使用整图呼吸，状态由服务端呈现控制。' }),
  leech: rig([32.1, 33.8], 8.3335, [2, 3], [part('left-antenna', [0], [26.95, 33.82], 'antenna', -1),
    part('right-antenna', [1], [36.25, 33.024], 'antenna', 1)],
    { segment: true, leech: true, facing: Math.atan2(-12.6205,-1.081), description: '沿权威体节位置绘制连续身体，原生口器独立朝向吸血目标。' }),
  fly: rig([55, 55], 18.667, [0, 1], [
    part('left-wing', [2], [47.82, 54.9], 'wing', -1, 0, { z: 'over' }),
    part('right-wing', [3], [54.9, 47.82], 'wing', 1, Math.PI, { z: 'over' })],
    { description: '双翅各绕原生翅根快速拍动，按原 SVG 盖在身体上。' }),
  leafbug: rig([56.92, 56.92], 33.92, range(10, 16), leaf(),
    { description: '八足按两侧波相位绕根行走，触角独立；叶脉与叶形甲壳固定。' }),
  mantis: rig([60.79, 60.53], 30.8, range(6, 11), [...legs(0, 5, [59.714, 59.714], 3),
    part('left-forelimb', [12], [37.617, 48.455], 'mandible', -1),
    part('right-forelimb', [13], [45.931, 39.571], 'mandible', 1)],
    { recoil: true, description: '六足步进、两前肢绕根攻防开合；发射时刚体后坐，不自造 Peas 弹体。' }),
  termite_mound: rig([55, 55], 37.5, [0, 1, 2], [], { facing: 0,
    description: '土丘和洞口刚体锚定地面，召唤、潜地只用服务端状态，取消呼吸。' }),
  bush: rig([53.58, 56.42], 35.53, [0, 1], [
    part('north-leaves', range(2, 6), [53, 55], 'foliage', -1, 0, { z: 'over' }),
    part('east-leaves', range(7, 11), [55, 55], 'foliage', 1, 1.3, { z: 'over' }),
    part('west-leaves', range(12, 16), [53, 56], 'foliage', -1, 2.6, { z: 'over' }),
    part('south-east-leaves', range(17, 21), [55, 57], 'foliage', 1, 3.9, { z: 'over' }),
    part('south-leaves', range(22, 26), [53, 57], 'foliage', -1, 5.2, { z: 'over' })],
    { facing: 0, description: '灌木基底固定，原 SVG 五簇叶脉绕枝根细微摆动。' }),
  roach: rig([62.67, 62.69], 28.49, [2, 3, 6, 7, 8, 9], [
    part('head', [0, 1], [48.45, 48.45], 'head', 1),
    part('left-antenna', [4], [40.033, 48.168], 'antenna', -1),
    part('right-antenna', [5], [45.545, 42.004], 'antenna', 1)],
    { description: '以腹部实际包围盒中心对齐碰撞箱，颈部与两触角分根动作，不跟随触角重算中心。' }),
  moth: rig([55, 55], 20.8335, [0, 1], [
    part('left-antenna', [2, 3], [42.036, 47.929], 'antenna', -1, 0, { z: 'over' }),
    part('right-antenna', [4, 5], [47.929, 42.036], 'antenna', 1, 0, { z: 'over' }),
    part('left-wing', [6], [44.655, 52.242], 'wing', -1, 0, { z: 'over' }),
    part('right-wing', [7], [52.242, 44.655], 'wing', 1, Math.PI, { z: 'over' })],
    { description: '双翅绕翅根拍动，触角连同端球绕触角根摆动，身体不拉伸。' }),
  hel_beetle: rig([55, 55], 27.32, range(10, 18), range(0, 4).map(i =>
    part(`crown-spike-${i}`, [i * 2, i * 2 + 1], [48 - i * 3, 34 + i * 3], 'antenna', 1, i)),
    { teleport: true, description: '原生壳与斑点刚体、五根额刺微摆；服务端传送状态绘红圈与五角星。' }),
  wasp: rig([60.9, 60.9], 30.39, [2, 3, 4], [
    part('left-antenna', [5], [37.185, 47.025], 'antenna', -1),
    part('right-antenna', [6], [47.025, 37.185], 'antenna', 1)],
    { serverMissile: true, exclude: [0, 1], description: '原生尾弹拆成独立装填和发射实体；本体只保留条纹身体与触角。' }),
  hel_spider: rig([55, 55], 14.584, range(8, 13), legs(0, 7, [55, 55], 4),
    { description: '八足各自绕身体根部交替步进，地狱额刺与头胸固定。' }),
  hel_centipede: { ...centipede(true), description: '从本种头 SVG 提取红色头与带尾刺后节，按各自中心和半径校准，左右足波动。' },
  hel_wasp: rig([61.7, 61.7], 29.57, [10, 11, 12], [],
    { serverMissile: true, exclude: range(0, 9), description: '原图五枚前部导弹拆为独立实体，挂点、大小和朝向共用 SVG 测量结果。' }),
  nazar_beetle: rig([61.6, 61.6], 29.44, range(4, 8), beetleArms(),
    { description: '两原生口钳绕颌根开合，蓝壳与 Nazar 眼的嵌套路径完整固定。' }),
  mecha_wasp: rig([60.9, 60.9], 30.39, range(6, 13), [
    part('left-antenna', [14], [37.185, 47.025], 'antenna', -1),
    part('right-antenna', [15], [47.025, 37.185], 'antenna', 1)],
    { serverMissile: true, exclude: range(0, 5), description: '触角分根动作；卡片尾部假挂弹剥离，挂弹仅显示服务器独立 missile 实体的原 SVG。' }),
  mecha_spider: rig([55, 55], 14.583, range(8, 17), legs(0, 7, [55, 55], 4),
    { description: '八机械足独立错相行走，传感器与红眼保持身体坐标不漂移。' }),
  golden_leafbug: rig([56.92, 56.92], 33.92, range(10, 16), leaf(),
    { description: '沿本种金色 SVG 拆八足和双触角，叶脉完整随固定甲壳。' }),
  mecha_crab: rig([55, 55], 26, range(12, 19), [...legs(0, 7, null, 4, true),
    part('left-claw', [8, 9], [37, 60], 'mandible', -1),
    part('right-claw', [10, 11], [60, 37], 'mandible', 1),
    part('turret', [22, 23, 24], [55, 55], 'turret', 1, 0, { z: 'over' }),
    part('laser', [20, 21], [55, 55], 'laser', 1, 0, { z: 'over' })],
    { description: '八足原生折线按髋和膝两级关节运动，双钳开合，炮塔瞄准与原 SVG 红色激光同轴。' }),
  pharaoh_beetle: rig([61.6, 61.6], 29.44, range(4, 31), beetleArms(),
    { description: '双口钳绕原生颌根运动；法老面具、绷带和甲壳保持同一刚体。' }),
  tomb: rig([55.81, 55.81], 36.82, range(0, 8), [], { description: '原生墓石锚定地面；死亡锁定和残影沿快照时间淡出，不呼吸。' }),
  silverfish: rig([54.27, 54.26], 26.17, [10, 11, 14], [...legs(0, 5, [55, 55], 3),
    part('tail-middle', [6, 7], [73.586, 74.54], 'tail', 1, 0, { z: 'over' }),
    part('tail-side', [8, 9], [72.458, 67.632], 'tail', -1, 1, { z: 'over' }),
    part('antenna', [12, 13], [41.443, 34.528], 'antenna', 1)],
    { description: '按身体 26.17 原生半径校准，六足行走、两尾须摆动、长触角绕根，保持体型。' }),
  garbage: rig([55.78, 55.78], 36.09, [0, 1, 2], [part('scrap', [3, 4], [32, 35], 'scrap', 1, 0, { z: 'over' })],
    { description: '垃圾主体固定，原生突出碎片仅受权威受击动作绕连接处轻晃。' }),
  diver_ant: rig([50.28, 50.28], 16.3335, [4, 5, ...range(6, 17)], [
    part('left-wing', [2], [48.736, 52.701], 'wing', -1, 0, { z: 'under' }),
    part('right-wing', [3], [52.701, 48.736], 'wing', 1, Math.PI, { z: 'under' })],
    { underBody: [0, 1], description: '按原 SVG 顺序绘制腹部、双翅、头部与潜水镜，翅膀独立绕根拍动。' }),
  ghost: rig([0, 0], 25, [], [], { facing: 0, face: 'flower', procedural: 'ghost',
    description: 'Flower 模板的灰色身体与五官，脸不随朝向转动；轮廓慢转并局部布朗运动，离屏合成后统一透明。' }),
});

export function nativeRigDefinition(entry, bodyPart = 0) {
  const definition = NATIVE_MOB_RIGS[entry.key];
  if (!definition) return null;
  if (!bodyPart || !definition.segment) return definition;
  if (definition.leech) return { ...definition, anchor: [47.929, 62.071], parts: [], leechBody: true };
  return { ...definition.segmentRig, description: definition.description, facing: definition.facing, segment: true };
}
