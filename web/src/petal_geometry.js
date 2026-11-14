// 原生 SVG 与程序生成花瓣共用同一个世界单位换算，裁剪不改变贴图原有尺寸。
export const PETAL_WORLD_CANVAS_SCALE=6;
export const PETAL_SOURCE_CANVAS_SIZE=110;

// 旧花瓣使用更大的场景贴图，独立于新花瓣的原生素材比例。
export const LEGACY_PETAL_WORLD_SCALE = 1.5;
export const LEGACY_PETAL_WORLD_CANVAS_SCALE = PETAL_WORLD_CANVAS_SCALE * LEGACY_PETAL_WORLD_SCALE;
