import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';
import { EXPANSION_PETALS } from '../web/src/expansion_content.js';
import { PETAL_IDS, RARITY_NAMES } from '../web/src/generated_ids.js';
import { expansionPetalStats, pharaohSummonRarity } from '../web/src/expansion_petal_info.js';

// Differential audit against the actual native arithmetic, not a second copied
// table of expected card values. Only the small scalar stats functions are
// translated; no native gameplay code or filesystem mutation is executed.
const read = name => readFileSync(new URL('../'+name,import.meta.url),'utf8');
const native = read('src/Server/Game/entities/petals/expansion_petals.cpp');
const logic = read('src/Server/Game/entities/petals/expansion_logic.h');
const petal = read('src/Server/Game/entities/petals/petal.h');
const config = read('src/Server/Game/entities/petals/expansion_petals.h');
function body(source, signature) {
  const start=source.indexOf(signature); assert.ok(start>=0,signature);
  const open=source.indexOf('{',start); let depth=1,i=open+1;
  while(depth && i<source.length){if(source[i]==='{')depth++;if(source[i]==='}')depth--;i++;}
  assert.equal(depth,0,signature);return source.slice(open+1,i-1);
}
function js(code) {
  return code.replace(/\/\/[^\n]*/g,'')
    .replace(/SPetalStats s;/g,'const s = {};')
    .replace(/\bconst (?:int|float) /g,'const ')
    .replace(/static_cast<float>\(/g,'Number(')
    .replace(/\bfloat\(/g,'Number(')
    .replace(/std::(max|min|pow|sqrt)/g,'Math.$1')
    .replace(/(\d+(?:\.\d*)?(?:e[+-]?\d+)?|\.\d+)f\b/gi,'$1')
    .replace(/::/g,'.');
}
const scope={Math,Number,P:Object.fromEntries(EXPANSION_PETALS.map(e=>[e.name,e.name])),
  ERarity:Object.fromEntries(RARITY_NAMES.map((name,id)=>[name,id])),
  game_config:{default_basic_mass:1,default_basic_base_radius:1}, expansion_logic:{},expansion_petal_config:{}};
vm.createContext(scope);
function compile(args, code){return vm.runInContext(`(function(${args}){${js(code)}})`,scope);}
scope.GetLevel=compile('rarity',body(read('src/Shared/tools.h'),'inline int GetLevel('));
scope.expansion_logic.Scale=compile('level',body(logic,'inline float Scale('));
scope.expansion_logic.HealingScale=compile('level',body(logic,'inline float HealingScale('));
scope.expansion_logic.BloodCopies=compile('level',body(logic,'inline int BloodCopies('));
scope.expansion_logic.PharaohSummonLevel=compile('crown_level',body(logic,'inline int PharaohSummonLevel('));
scope.Scale=r=>scope.expansion_logic.Scale(scope.GetLevel(r));
scope.HealScale=r=>scope.expansion_logic.HealingScale(scope.GetLevel(r));
scope.NonStack=compile('type',body(native,'bool NonStack('));
scope.FourShot=compile('type',body(native,'bool FourShot('));
for(const [,key,value] of config.matchAll(/inline float (\w+)\s*=\s*([^;]+);/g))
  scope.expansion_petal_config[key]=vm.runInContext(js(value),scope);
const nativeStats=compile('type,r',body(native,'SPetalStats GetPetalStats(').replace(/s\.mass = CHeavyBehavior\(\)\.GetPetalStats\(r\)\.mass \* 1\.5f;/g,''));
const normalize=compile('stats',body(petal,'inline void NormalizePetalStatsPerCopy('));
function close(a,b,label){assert.ok(Math.abs(a-b)<=Math.max(1,Math.abs(b))*1e-7,`${label}: client=${a}, native=${b}`);}
let comparisons=0;
for(const entry of EXPANSION_PETALS)for(let rarity=1;rarity<RARITY_NAMES.length;rarity++){
  const expected=nativeStats(entry.name,rarity), actual=expansionPetalStats(PETAL_IDS[entry.key],rarity);
  for(const field of ['damage','health','reload','preload'])close(actual[field],expected[field],`${entry.name}/${rarity}/${field}`);
  assert.equal(actual.baseCopies,expected.copy); assert.equal(actual.nonStack,!expected.stack);
  normalize(expected);
  for(const copies of [actual.baseCopies,actual.baseCopies+2]){
    const observed=expansionPetalStats(PETAL_IDS[entry.key],rarity,copies);
    close(observed.damagePerCopy,expected.damage,`${entry.name}/${rarity}/${copies}/damage per copy`);
    close(observed.healthPerCopy,expected.health,`${entry.name}/${rarity}/${copies}/health per copy`);
  }
  comparisons++;
}
for(let rarity=1;rarity<RARITY_NAMES.length;rarity++)
  assert.equal(pharaohSummonRarity(rarity),scope.expansion_logic.PharaohSummonLevel(scope.GetLevel(rarity)));
assert.deepEqual([1,4,5,6,7,8,9,10,11,12].map(pharaohSummonRarity),[1,1,2,3,4,5,6,6,7,1]);

// Exercise the production tooltip adapter as well as its scalar stats helper.
globalThis.document={getElementById:()=>({getContext:()=>({})})};
const {buildPetalInfo,recordLivePetalCopyCount}=await import('../web/src/petal_info.js');
const rows=(key,rarity=1)=>Object.fromEntries(buildPetalInfo(PETAL_IDS[key],rarity).rows.map(row=>[row.label,row.value]));
assert.equal(rows('pharaoh_crown',10).Summon,'Dying Mythic Bandage Beetle');
assert.equal(rows('pharaoh_crown',11).Summon,'Dying Ultra Bandage Beetle');
assert.equal(rows('pharaoh_crown',12).Summon,'Dying Common Bandage Beetle');
assert.equal(rows('pharaoh_crown',10)['Summon interval'],'1s');
assert.equal(rows('laser').Damage,'5');assert.equal(rows('laser')['Beam damage'],'50/s');
assert.equal(rows('pearl').Preload,'0.5s');assert.equal(rows('shell').Preload,'1.5s');
assert.equal(rows('mysterious_stick').Preload,'5s');assert.equal(rows('blueberries').Reload,'0.1s');
assert.equal(rows('blueberries',6)['Mana cost / copy'],'38.4');
recordLivePetalCopyCount(PETAL_IDS.peas,1,6,1);
assert.equal(rows('peas').Petals,'x6');assert.equal(rows('peas').Damage,'15');assert.equal(rows('peas').Durability,'5');
recordLivePetalCopyCount(PETAL_IDS.blood_stinger,6,4,1);
assert.equal(rows('blood_stinger',6).Damage,'8100');assert.equal(rows('blood_stinger',6).Durability,'1');
assert.equal(rows('blood_stinger',6)['Total damage'],'32.4k');assert.equal(rows('blood_stinger',6)['Self damage / copy'],'304');
recordLivePetalCopyCount(PETAL_IDS.fang,1,2,1);
assert.equal(rows('fang').Durability,'1');assert.equal(rows('fang').Damage,'15');
assert.equal(rows('talisman_of_evasion')['Luck radius'],undefined);
assert.equal(rows('domino')['Luck radius'],undefined);
assert.match(rows('mysterious_stick').Effect,/four friendly Sandstorms/);
assert.match(rows('totem').Effect,/Kills/);
assert.doesNotMatch(rows('privet_berry').Effect,/mana/i);
console.log(`PASS ${comparisons} native/card stat profiles, talent-copy normalization, Pharaoh rarity mapping, preload and tooltip corrections`);
