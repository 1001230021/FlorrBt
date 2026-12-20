import { PETAL_IDS, RARITY_IDS, RARITY_NAMES } from './generated_ids.js';
import { EXPANSION_PETALS } from './expansion_content.js';

const byId = new Map(EXPANSION_PETALS.map(e => [PETAL_IDS[e.key], e.key]));
export const expansionNonStackKeys = Object.freeze(['salt','clover','cutter','sponge','root','mysterious_powder','poo','nazar_amulet','monstera','mecha_antennae','paranormal_goggles','champion_crown','pharaoh_crown']);
const levelOf = r => r === RARITY_IDS.expensive ? 1 : r === RARITY_IDS.unique ? 9 : r === RARITY_IDS.primordial ? 10 : Math.max(1, Math.min(9, r));
const four = new Set(['grapes','sand','peas','blueberries']);
// GetLevel maps Eternal/Unique to 9 and Expensive to 1 before the subtraction.
export function pharaohSummonRarity(rarity) {
  return Math.max(1, levelOf(rarity) - 2);
}
export function expansionBaseCopies(type, rarity) {
  const key = byId.get(type);
  if (!key) return null;
  if (four.has(key)) return 4;
  if (key === 'blood_stinger') return levelOf(rarity) >= 7 ? 5 : levelOf(rarity) >= 6 ? 3 : 1;
  return 1;
}
// Total slot damage/health before the server's per-copy normalization. Values
// mirror CExpansionBehavior::GetPetalStats, not the Wiki's per-copy table.
const base = {
  square:[0,0,60],grapes:[12,20,1.5],salt:[10,10,2.5],sand:[20,5,1.5],
  starfish:[5,7,1.5],pearl:[20,50,4],jelly:[10,10,10],claw:[5,10,3.5],shell:[5,25,3.5],
  cutter:[0,0,0],sponge:[0,0,2.5],fang:[15,1,3.5],peas:[60,20,1.5],
  mysterious_stick:[0,0,4],clover:[10,10,2.5],mysterious_powder:[0,10,4],poo:[5,5,2.5],
  lotus:[0,0,2.5],cotton:[0,2,1.5],dark_mark:[0,10,1],rubber:[1,30,2.5],
  blood_stinger:[100,1,7.5],bur:[5,5,2],root:[0,0,5],ankh:[0,10,256],dice:[10,10,2.5],
  talisman_of_evasion:[10,10,2.5],poker_chip:[7,1,2.5],card:[5,30,2.5],privet_berry:[0,1,4],
  blueberries:[120,20,.1],magic_cotton:[0,0,1.5],magic_stick:[0,0,4],coral:[11,1,1.5],
  nazar_amulet:[0,0,60],mecha_missile:[35,2,1.5],monstera:[0,75,2.5],mecha_antennae:[0,0,0],
  laser:[5,10,5],domino:[1,16,1],pharaoh_crown:[0,0,1],totem:[0,0,2.5],
  electric_web:[0,5,3],clay:[5,10,2],dead_leaf:[16,12,1.8],bean:[20,12,2],champion_crown:[0,0,0],
  paranormal_goggles:[0,0,0],
};
const behavior = {
  square:'Summons a harmless Square.', grapes:'Four poisonous projectiles.', salt:'Reflects damage; strongest copy only.',
  sand:'Four close-orbit copies.', starfish:'Regenerates health up to 75% of maximum.', pearl:'Thrown pearl collides with walls; maximum distance 1 tile.',
  jelly:'Knockback on contact.', claw:'Deals bonus damage against enemies above 80% health.', shell:'Durable shell with a 1.5-second preload.',
  cutter:'Rotating outer gear increases flower contact damage.', sponge:'Defers damage; remaining debt is settled when removed.',
  fang:'Heals the flower from damage dealt.', peas:'Fires four peas.', mysterious_stick:'Summons four friendly Sandstorms lasting 20 seconds.',
  clover:'Improves nearby luck rolls only, within 2 tiles.', mysterious_powder:'Speed bonus while safe; deactivates near threats.',
  poo:'Reduces enemy detection range.', lotus:'No health, damage, collision, or attack reach. Stays in neutral orbit.',
  cotton:'Absorbs incoming damage.', dark_mark:'Channels revival on a fallen ally.', rubber:'Absorbs lightning damage.',
  blood_stinger:'Self-damage occurs per spawned copy and cannot reduce the owner below 1 HP.',
  bur:'Temporarily reduces enemy armor.', root:'Builds armor while equipped.', ankh:'Returns to a placed marker in the same world.',
  dice:'Server rolls the damage multiplier.', talisman_of_evasion:'Chance to avoid incoming damage.', poker_chip:'Chance to avoid normal petal damage.',
  card:'Server selects the suit and its damage/durability profile.', privet_berry:'Consumes itself to trigger extra damage from the target’s strongest poison.',
  blueberries:'Four magic projectiles; spawning consumes mana.', magic_cotton:'Uses mana to absorb damage.', magic_stick:'Consumes mana to summon friendly Sandstorms.',
  coral:'Splits into smaller pieces when damaged.', nazar_amulet:'Three protective charges, then reloads.', mecha_missile:'Homing requires active Mecha Antennae of at least the missile’s level.',
  monstera:'Placed healing field; strongest overlapping effect applies.', mecha_antennae:'Vision bonus is 95% of Antennae’s bonus.',
  laser:'Continuous beam, blocked by walls.', domino:'Server rolls both halves; damage is their product.',
  pharaoh_crown:'Every second summons a dying Bandage Beetle three levels below the crown, with a minimum of Common.', totem:'Kills grant healing stacks lasting 10 seconds.',
  electric_web:'Placed electric web; speed multiplier is Web + 0.05 (slightly less slow).', clay:'Grows with distance travelled, up to 20× after 10 tiles.',
  dead_leaf:'Trades longer reload for stronger petal durability.', bean:'Checks for allied players within an 8-tile radius.',
  paranormal_goggles:'Reveals Ghosts of any rarity; costs 20% vision. Damage still requires sufficient rarity.', champion_crown:'Grants nearby allies an extra Super Basic.',
};

export function expansionPetalStats(type, rarity, copies = expansionBaseCopies(type, rarity)) {
  const key = byId.get(type);
  if (!key) return null;
  const level = levelOf(rarity), scale = 3 ** (level - 1), healScale = 3 ** Math.min(5, level - 1) * Math.sqrt(3) ** Math.max(0, level - 6);
  let [damage, health, reload] = base[key];
  damage *= scale; health *= scale;
  const baseCopies = expansionBaseCopies(type, rarity);
  copies = Math.max(1, Math.floor(Number(copies) || baseCopies));
  if (key === 'fang') health = 1;
  if (key === 'cotton') health = 2 * healScale;
  if (key === 'blood_stinger' || key === 'coral') health = baseCopies;
  if (key === 'ankh') reload = 256 / 2 ** (level - 1);
  if (key === 'square') reload = level <= 6 ? 60 : level === 7 ? 120 : level === 8 ? 600 : 3600;
  if (key === 'privet_berry' || key === 'nazar_amulet') reload *= .7 ** (level - 1);
  let preload = reload;
  if (['pearl','grapes','peas','blueberries','mecha_missile','ankh','monstera','electric_web','magic_stick'].includes(key)) preload = .5;
  if (['blueberries','mecha_missile'].includes(key)) preload = 0;
  if (key === 'shell') preload = 1.5;
  if (key === 'mysterious_stick') preload = 5;
  if (key === 'ankh') { preload=reload;reload=.5; }
  return { key, level, copies, baseCopies, damage, health, reload, preload, scale, healScale,
    damagePerCopy: damage / baseCopies, healthPerCopy: health / baseCopies,
    summonRarity: key === 'pharaoh_crown' ? pharaohSummonRarity(rarity) : null,
    selfDamage: key === 'blood_stinger' ? 5 * scale / copies : 0,
    nonStack: expansionNonStackKeys.includes(key), behavior: behavior[key] };
}

export function addExpansionPetalInfo(type, rarity, {addRow,addNumber,addSeconds,addCombat,rarityName = value => RARITY_NAMES[value]}, copies) {
  const stats = expansionPetalStats(type, rarity, copies);
  if (!stats) return false;
  const { key, level, damage, health, reload, preload, scale, healScale, selfDamage } = stats;
  // Talent copies are added after NormalizePetalStatsPerCopy on the server;
  // they must not divide the damage or health of each existing copy again.
  addCombat(damage, health, reload, {copy:stats.copies, normalizationCopies:stats.baseCopies, preload});
  if (key === 'fang') addRow('Durability rule', '10G at every rarity');
  if (key === 'blood_stinger') { addNumber('Total damage', stats.damagePerCopy * stats.copies); addNumber('Self damage / copy', selfDamage); }
  if (key === 'lotus') { addRow('Collision', 'None'); addRow('Attack range', 'None'); addNumber('Poison resistance', 14*scale, '/s'); }
  if (key === 'bean') { addRow('Ally radius', '8 tiles'); addNumber('Damage while alone', 30*scale); }
  if (key === 'pearl') { addRow('Max travel', '1 tile'); addRow('Walls', 'Collides'); }
  if (['dice','clover','poker_chip'].includes(key)) addRow('Luck radius', '2 tiles (RNG only)');
  if (key === 'cutter') addNumber('Contact damage bonus',27*healScale);
  if (key === 'clover') addNumber('Luck',.1*level);
  if (key === 'pharaoh_crown') {
    addRow('Summon', `Dying ${rarityName(stats.summonRarity)} Bandage Beetle`);
    addNumber('Summon level', stats.summonRarity);
    addSeconds('Summon interval',1);
  }
  if (key === 'blueberries') { addSeconds('Reload',stats.reload); addNumber('Mana cost / copy', 1.2 * 2 ** (level - 1)); }
  if (key === 'card') { addRow('Damage multiplier','×1–4 by suit'); addRow('Durability multiplier','50–100% by suit'); }
  if (key === 'domino') addRow('Damage multiplier','×1–36 by roll; durability is fixed');
  if (key === 'poker_chip') addRow('Maximum evasion','95%');
  if (key === 'talisman_of_evasion') addNumber('Normal damage evasion', 3 * level, '%');
  if (key === 'nazar_amulet') addRow('Charges','3');
  if (key === 'mecha_antennae') addRow('Vision','95% of Antennae bonus');
  if (key === 'electric_web') addRow('Speed multiplier','Web + 0.05');
  if (key === 'laser') { addNumber('Beam damage',50*scale,'/s'); addRow('Beam length','0.5 tile'); }
  if (stats.nonStack) addRow('Stacking','Does not stack');
  addRow('Effect',stats.behavior);
  return true;
}

export function nazarGuardSeconds(rarity) {
  return ({[RARITY_IDS.super]:.5,[RARITY_IDS.eternal]:1,[RARITY_IDS.unique]:1,[RARITY_IDS.primordial]:3})[rarity] || 0;
}
