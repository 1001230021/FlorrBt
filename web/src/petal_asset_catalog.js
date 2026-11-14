import { PETAL_IDS, PETAL_ICON_IDS, RARITY_IDS } from './generated_ids.js';
import { PETAL_NATIVE_BOXES } from './native_petal_geometry.js';
import { PETAL_WORLD_CANVAS_SCALE, PETAL_SOURCE_CANVAS_SIZE } from './petal_geometry.js';

// 素材文件名沿用本地原图，不能用运行时类型的 slug 猜测路径。
const aliases = Object.freeze({
  mysterious_stick: 'stick', mysterious_powder: 'powder', dark_mark: 'mark',
  blood_stinger: 'stinger_red', talisman_of_evasion: 'talisman', poker_chip: 'chip',
  privet_berry: 'privet', magic_cotton: 'cotton_cyan', magic_stick: 'stick_cyan',
  nazar_amulet: 'nazar', mecha_missile: 'missile_guided', mecha_antennae: 'antennae_red',
  pharaoh_crown: 'crown', electric_web: 'web_cyan', dead_leaf: 'dead_leaf', eou_pheromone: 'honey',
  magic_leaf: 'leaf_cyan', magic_stinger: 'stinger_cyan', magic_missile: 'missile_cyan',
  magic_bubble: 'bubble_cyan', magic_lightning: 'lightning_cyan', magic_cactus: 'cactus_cyan',
  brush: 'basic', eraser: 'basic',
});
const names = new Map(Object.entries(PETAL_IDS).map(([key, id]) => [id, key]));
export function petalKey(type) {
  if (typeof type === 'number') return names.get(type) || '';
  const key = String(type || '').replace(/([a-z0-9])([A-Z])/g, '$1_$2').toLowerCase();
  return ({ chip: 'poker_chip', powder: 'mysterious_powder', crown: 'pharaoh_crown' })[key] || key;
}
export function petalAssetFor(type, rarity = 0) {
  const key = petalKey(type);
  if (!Object.hasOwn(PETAL_IDS, key) || key === 'none') return '';
  if (key === 'fragment' && rarity === RARITY_IDS.unique) return './assets/petals/mjolnir.svg';
  const file = aliases[key] || PETAL_ICON_IDS[PETAL_IDS[key]];
  return typeof file === 'string' ? `./assets/petals/${file}.svg` : '';
}

// 以下边界由去文字、去装备预览身体后的原 SVG 实际像素边界测量。
const viewports = Object.freeze({ "amanita_muscaria":{"body":"16.772 9.4297 53.0289 53.0289"},"amulet":{"body":"37.2743 37.2317 35.4513 35.4513"},"ankh":{"body":"27.8694 28.1266 53.2613 53.2613"},"antennae":{"body":"29.5428 33.0998 50.9143 50.9143"},"antennae_red":{"body":"27.8456 30.4031 54.3089 54.3089","equipment":"27.8456 30.4031 54.3089 54.3089"},"ant_egg":{"body":"47.3631 33.0774 43.2 43.2"},"bandage":{"body":"30.8112 30.7681 48.3777 48.3777"},"basic":{"body":"37.2567 37.2136 35.4867 35.4867"},"basil":{"body":"20.6503 26.6469 57.0967 57.0967"},"battery":{"body":"30.8543 30.8107 48.292 48.292"},"bean":{"body":"33.8753 26.76 40.163 40.163"},"beetle_egg":{"body":"31.9342 31.8914 46.1317 46.1317"},"black_fungus":{"body":"22.2103 22.2336 65.6 65.6"},"blood_sacrifice":{"body":"32.9577 33.4147 42.8836 42.8836"},"blueberries":{"body":"53.3896 41.4231 26.2291 26.2291"},"bone":{"body":"26.4712 19.3286 57.0575 57.0575"},"broccoli":{"body":"27.8233 31.5796 48.1541 48.1541"},"broken_egg":{"body":"37.076 32.3333 35.0473 35.0473"},"bubble":{"body":"36.4866 36.4441 37.0278 37.0278"},"bubble_cyan":{"body":"36.4866 36.4441 37.0278 37.0278"},"bulb":{"body":"32.1049 33.3614 47.5902 47.5902"},"bur":{"body":"38.4505 38.4075 33.099 33.099"},"cactus":{"body":"29.5431 29.5 50.9143 50.9143"},"cactus_cyan":{"body":"29.5431 29.5 50.9143 50.9143"},"card":{"body":"29.6534 29.6104 50.6932 50.6932"},"carrot":{"body":"30.5589 28.4161 61.0829 61.0829"},"champion_crown":{"body":"27.3874 16.1071 55.2243 55.2243","equipment":"37.3917 8.4235 35.2167 35.2167"},"charging_battery":{"body":"4.112 17.9305 74.0524 74.0524"},"chip":{"body":"32.6283 32.5856 44.7434 44.7434"},"claw":{"body":"25.4056 25.4633 54.9882 54.9882"},"clay":{"body":"32.2129 32.8706 44.5738 44.5738"},"clover":{"body":"33.4435 33.0 40.9133 40.9133"},"cogwheel":{"body":"30.2487 30.2057 49.5027 49.5027"},"coin":{"body":"32.6288 32.5858 44.7425 44.7425"},"compass":{"body":"33.3997 33.3572 43.2002 43.2002"},"compass_ultra":{"body":"8.5421 7.9421 69.0141 69.0141"},"coral":{"body":"20.9585 29.0157 61.6829 61.6829"},"corn":{"body":"26.9732 27.8303 54.4541 54.4541"},"corruption":{"body":"28.2277 26.0848 53.5453 53.5453"},"cotton":{"body":"27.2443 28.6011 55.9122 55.9122"},"cotton_cyan":{"body":"27.2443 28.6011 55.9122 55.9122"},"crown":{"body":"25.9505 31.4072 58.0997 58.0997","equipment":"26.0971 28.9943 57.8065 57.8065"},"cutter":{"body":"27.9661 27.9497 54.0 54.0","equipment":"27.9661 27.9497 54.0 54.0"},"dahlia":{"body":"56.1282 41.2834 26.2289 26.2289"},"dandelion":{"body":"33.8132 26.6706 42.3728 42.3728"},"dice":{"body":"31.0098 30.9666 47.9806 47.9806"},"disc":{"body":"31.8556 31.8131 46.2877 46.2877"},"domino":{"body":"27.3657 27.3227 55.2686 55.2686"},"douli":{"body":"10.7751 11.4041 88.0412 88.0412"},"dust":{"body":"43.8026 44.0432 21.748 21.748"},"fang":{"body":"35.8069 35.7649 38.3841 38.3841"},"faster":{"body":"41.8854 41.8423 26.2291 26.2291"},"fragment":{"body":"44.4777 42.4351 26.8448 26.8448"},"glass":{"body":"32.8913 34.1487 44.6169 44.6169"},"golden_leaf":{"body":"31.0663 26.9231 50.0684 50.0684"},"grapes":{"body":"54.0884 41.9822 26.2291 26.2291"},"hallucinogenic_mushroom":{"body":"26.4623 5.5354 61.9543 61.9543"},"heavy":{"body":"30.3142 30.2714 49.3717 49.3717"},"honey":{"body":"35.7139 35.6709 38.5722 38.5722"},"iris":{"body":"43.5879 43.4425 23.1423 23.1423"},"jelly":{"body":"36.4866 36.4441 37.0278 37.0278"},"laser":{"body":"31.9081 24.7653 46.1837 46.1837"},"leaf":{"body":"31.0663 26.9231 50.0684 50.0684"},"leaf_cyan":{"body":"31.0663 26.9231 50.0684 50.0684"},"lentil":{"body":"37.4171 37.3743 35.1659 35.1659"},"light":{"body":"41.8854 41.8423 26.2291 26.2291"},"lightning":{"body":"36.842 36.799 36.3161 36.3161"},"lightning_cyan":{"body":"36.842 36.799 36.3161 36.3161"},"lotus":{"body":"32.5036 32.4606 44.9928 44.9928"},"magic_eye":{"body":"-6.359 0.3635 76.0644 76.0644"},"magnet":{"body":"33.3446 31.3015 44.5102 44.5102"},"mark":{"body":"33.4474 31.4044 47.1055 47.1055"},"mimic":{"body":"32.8239 31.3809 44.5521 44.5521"},"missile":{"body":"41.8179 40.5749 33.5632 33.5632"},"missile_cyan":{"body":"41.8179 40.5749 33.5632 33.5632"},"missile_guided":{"body":"36.0083 39.7652 48.7842 48.7842"},"mjolnir":{"body":"15.2711 16.3431 79.4578 79.4578"},"monstera":{"body":"28.122 26.3796 54.7553 54.7553"},"moon":{"body":"31.8571 31.8147 46.2856 46.2856"},"nazar":{"body":"31.9157 31.2728 46.9689 46.9689"},"orange":{"body":"53.3467 32.3609 44.3535 44.3535"},"orb":{"body":"38.8 38.757 32.4 32.4"},"paranormal_goggles":{"body":"21.9455 14.4825 66.109 66.109","equipment":"22.439 2.5025 65.123 65.123"},"pearl":{"body":"28.0 27.9575 54.0 54.0"},"peas":{"body":"29.7854 41.8425 26.2291 26.2291"},"pincer":{"body":"44.9236 37.1808 26.5528 26.5528"},"plank":{"body":"20.0706 20.0276 69.859 69.859"},"pollen":{"body":"41.8854 41.8423 26.2291 26.2291"},"poo":{"body":"26.6968 25.2535 53.4065 53.4065"},"powder":{"body":"37.7572 36.8137 31.0856 31.0856"},"privet":{"body":"43.4288 43.3859 23.1423 23.1423"},"relic":{"body":"37.257 37.2147 35.4861 35.4861"},"rice":{"body":"37.8453 37.8022 34.3094 34.3094"},"rock":{"body":"31.9216 33.4785 45.1577 45.1577"},"root":{"body":"17.9748 21.1321 65.2507 65.2507"},"rose":{"body":"37.2567 37.2136 35.4867 35.4867"},"rubber":{"body":"33.4984 33.4558 43.0028 43.0028"},"salt":{"body":"34.0022 34.7594 41.1957 41.1957"},"sand":{"body":"58.862 44.157 21.6 21.6"},"sawblade":{"body":"22.6509 22.6085 64.698 64.698"},"shell":{"body":"30.8001 32.6568 43.8005 43.8005"},"shovel":{"body":"25.2834 30.4403 55.0331 55.0331"},"soil":{"body":"36.4855 37.2427 37.0289 37.0289"},"sponge":{"body":"28.8514 28.1083 53.0975 53.0975"},"square":{"body":"32.388 32.345 45.2239 45.2239"},"starfish":{"body":"28.4431 23.7995 58.714 58.714"},"stick":{"body":"37.197 40.4545 36.206 36.206"},"stick_cyan":{"body":"37.197 40.4545 36.206 36.206"},"stinger":{"body":"43.1472 45.6042 18.7056 18.7056"},"stinger_cyan":{"body":"43.1472 45.6042 18.7056 18.7056"},"stinger_red":{"body":"40.8331 43.2899 23.3339 23.3339"},"stinger_split":{"body":"28.8472 45.6042 18.7056 18.7056"},"talisman":{"body":"38.969 36.3256 38.2619 38.2619"},"third_eye":{"body":"37.257 37.2143 35.486 35.486"},"tomato":{"body":"24.3527 24.6091 58.4952 58.4952"},"totem":{"body":"27.6054 23.8629 57.3886 57.3886"},"trapper":{"body":"95.6633 28.923 31.792 31.792"},"triangle":{"body":"39.3389 32.1962 31.3216 31.3216"},"uranium":{"body":"38.2383 38.5958 32.7233 32.7233"},"wax":{"body":"29.5696 29.5263 50.8618 50.8618"},"web":{"body":"36.2725 37.8288 36.8556 36.8556"},"web_cyan":{"body":"36.2725 37.8288 36.8556 36.8556"},"white_fungus":{"body":"22.2103 22.2336 65.6 65.6"},"wing":{"body":"31.9915 28.7485 42.6176 42.6176"},"yggdrasil":{"body":"34.0156 33.9726 41.9687 41.9687"},"yin_yang":{"body":"36.4861 36.4426 37.0289 37.0289"},"yucca":{"body":"36.8236 36.7806 36.3528 36.3528"} });
const equipment = Object.freeze({
  cutter: Object.freeze({ layer: 'under', offsetY: 0, radiusScale: 1.23, rotationSpeed: 2.8 }),
  pharaoh_crown: Object.freeze({ layer: 'over', offsetY: -.85, radiusScale: .85, rotationSpeed: 0 }),
  champion_crown: Object.freeze({ layer: 'over', offsetY: -.85, radiusScale: .85, rotationSpeed: 0 }),
  paranormal_goggles: Object.freeze({ layer: 'over', offsetY: -.3, radiusScale: .85, rotationSpeed: 0 }),
  mecha_antennae: Object.freeze({ layer: 'over', offsetY: -.7, radiusScale: .85, rotationSpeed: 0 }),
});
export function petalAssetInfo(type, rarity = 0) {
  const asset = petalAssetFor(type, rarity);
  if (!asset) return null;
  const key = petalKey(type), file = asset.slice(asset.lastIndexOf('/') + 1, -4);
  return { key, asset, viewBox: PETAL_NATIVE_BOXES[file]?.join(' ') || viewports[file]?.body || null,
    equipmentViewBox: viewports[file]?.equipment || viewports[file]?.body || null,
    equipment: equipment[key] || null,
    // 原图机身/弹体朝向；调用方用 angle-sourceAngle 旋转，不能统一减 π/4。
    sourceAngle: key === 'mecha_missile' ? Math.atan2(26.922, 5.016) :
      ['missile','magic_missile'].includes(key) ? Math.atan2(20.55,17.527) :
      key === 'laser' ? Math.atan2(664.866, 527.606) : null,
    beamAsset: key === 'laser' ? './assets/petals/laser_beam.svg' : null,
    singleAsset: key === 'peas' ? './assets/petals/pea_missile.svg' : null };
}

export function petalWorldRadiusScale(type, rarity = 0) {
  const box=petalAssetInfo(type,rarity)?.viewBox?.split(/\s+/).map(Number);
  return box?.length===4 && box.every(Number.isFinite)?Math.max(box[2],box[3])*PETAL_WORLD_CANVAS_SCALE/(2*PETAL_SOURCE_CANVAS_SIZE):1;
}

// 纯字符串适配：不访问 DOM，不测量布局，不加载图片。保留 Cutter 的孔洞 clipPath。
export function preparePetalAssetSvg(svg, type, rarity = 0, { equipment: worn = false, single = false, part = 'body' } = {}) {
  const info = petalAssetInfo(type, rarity);
  if (!info || typeof svg !== 'string') return svg;
  let text = svg.replace(/<text\b[^>]*>[\s\S]*?<\/text>/gi, '');
  text = text.replace(/<path\b[^>]*>/g, (node, offset, all) => {
    // 原图文字是一对相同 d 的黑色描边与白色填充路径。
    if (/stroke=["']#000(?:000)?["']/.test(node) && /fill=["']none["']/.test(node)) {
      const next = all.slice(offset + node.length).match(/^\s*(<path\b[^>]*>)/)?.[1];
      if (next && /fill=["']#fff(?:fff)?["']/.test(next) &&
          next.match(/\bd="([^"]*)"/)?.[1] === node.match(/\bd="([^"]*)"/)?.[1]) return '';
    }
    if (/fill=["']#fff(?:fff)?["']/.test(node)) {
      const before = all.slice(0, offset), previous = before.match(/<path\b[^>]*>\s*$/)?.[0];
      if (previous && /stroke=["']#000(?:000)?["']/.test(previous) &&
        previous.match(/\bd="([^"]*)"/)?.[1] === node.match(/\bd="([^"]*)"/)?.[1]) return '';
    }
    if (worn && /fill-opacity=["']\.?0?2["']/.test(node)) return '';
    if (info.key === 'laser' && part === 'body' && /fill=["']red["']/.test(node) && /fill-opacity=/.test(node)) return '';
    return node;
  });
  if (single && ['grapes', 'sand', 'peas', 'blueberries'].includes(info.key)) {
    let count = 0;
    text = text.replace(/<path\b[^>]*>/g, node => ++count > 2 ? '' : node);
  }
  const box = worn ? info.equipmentViewBox : info.viewBox;
  if (box) text = text.replace(/(<svg\b[^>]*\bviewBox=)["'][^"']*["']/, `$1"${box}"`);
  return text;
}
