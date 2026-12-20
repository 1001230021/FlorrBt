import assert from "node:assert/strict";
import { readFileSync } from "node:fs";

const petal = readFileSync(new URL("../src/Server/Game/entities/petals/petal.h", import.meta.url), "utf8");
const petalCpp = readFileSync(new URL("../src/Server/Game/entities/petals/petal.cpp", import.meta.url), "utf8");
const readBehavior = file => readFileSync(new URL(`../src/Server/Game/entities/petals/behaviors/${file}.cpp`, import.meta.url), "utf8");
const behavior = ["orbit", "targeting"].map(readBehavior).join("\n");
function section(text, first, next) {
  const start = text.indexOf(first);
  assert.ok(start >= 0, "Missing " + first);
  const end = next ? text.indexOf(next, start + first.length) : text.length;
  assert.ok(end > start, "Missing boundary " + next);
  return text.slice(start, end);
}
const saw = section(readBehavior("contact"), "CSawbladeBehavior::", "CFragmentBehavior::");

assert.match(petal, /SEntityHandle m_orbit_anchor_ref/);
assert.match(petal, /RefreshOrbitAnchor\(CFlower\* flower\)/);
assert.match(petalCpp, /GetPetalType\(\) == EPetalType::Moon[\s\S]*?m_orbit_anchor_ref = flower->GetHandle\(\)/);
assert.match(petalCpp, /GetMoonPetal\(\)[\s\S]*?anchor = moon && moon != this[\s\S]*?m_orbit_anchor_ref = anchor \? anchor->GetHandle\(\)/);
assert.match(petalCpp, /ResolveEntity\(m_orbit_anchor_ref\)/);
assert.match(petalCpp, /RefreshOrbitAnchor\(flower\);[\s\S]*?petal->Pos\(\) = petal->GetOrbitAnchor\(\)/);
assert.match(behavior, /CEntity\* anchor = owner->GetOrbitAnchor\(\);[\s\S]*?anchor == flower/);
assert.match(behavior, /CEntity\* anchor = owner->GetOrbitAnchor\(\);[\s\S]*?return anchor \? anchor->Pos\(\) : flower->Pos\(\)/);
assert.match(behavior, /const bool heavy = type == EPetalType::Heavy/);
assert.match(behavior, /m_defending && !heavy[\s\S]*?default_petal_defend_offset/);
assert.match(saw, /m_attacking[\s\S]*?default_petal_attack_offset/);
assert.doesNotMatch(saw, /GetFinalStats\(\)->reach/);
const plank = section(readBehavior("utility"), "CPlankBehavior::", "CTomatoBehavior::");
assert.match(plank, /MovePetalToOrbit\(owner, flower, GetNeutralOrbitDistance\(owner, flower\)/);
assert.doesNotMatch(plank, /orbit_distance\s*\+=\s*game_config::default_petal_defend_offset/);
const slotMotion = section(behavior, "CPetalBehavior::GetSlotMotionTarget", "float GetLockedTargetAcceleration");
assert.match(slotMotion, /EPetalType::Honey: case EPetalType::Plank/);
assert.doesNotMatch(slotMotion, /owner->GetPetalType\(\) == EPetalType::Plank[\s\S]*?default_petal_defend_offset/);
const orange = section(readBehavior("thrown"), "COrangeBehavior::");
assert.match(orange, /m_attacking[\s\S]*?default_petal_attack_offset[\s\S]*?m_defending[\s\S]*?default_petal_defend_offset/);
console.log("PASS Moon orbit anchor, generation anchor, defense reduction and Sawblade base attack reach");
