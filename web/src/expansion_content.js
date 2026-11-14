import { petalAssetFor } from './petal_asset_catalog.js';
// Wiki numbers identify source art only. Runtime IDs always come from generated_ids.
const petals = [
  ['Square',4,'spin'],['Grapes',10,'sway'],['Salt',23,'still'],['Sand',26,'spin'],
  ['Starfish',31,'breathe'],['Pearl',32,'still'],['Jelly',34,'breathe'],['Claw',35,'pinch'],
  ['Shell',36,'still'],['Cutter',37,'gear'],['Sponge',40,'breathe'],['Fang',42,'still'],
  ['Peas',44,'sway'],['MysteriousStick',45,'sway'],['Clover',46,'sway'],
  ['MysteriousPowder',47,'shimmer'],['Poo',52,'still'],['Lotus',54,'sway'],
  ['Cotton',56,'breathe'],['DarkMark',61,'shimmer'],['Rubber',62,'breathe'],
  ['BloodStinger',63,'still'],['Bur',64,'spin'],['Root',65,'sway'],['Ankh',66,'shimmer'],
  ['Dice',67,'spin'],['TalismanOfEvasion',68,'shimmer'],['PokerChip',75,'spin'],
  ['Card',76,'sway'],['PrivetBerry',78,'breathe'],['Blueberries',82,'breathe'],
  ['MagicCotton',83,'breathe'],['MagicStick',89,'shimmer'],['Coral',90,'sway'],
  ['NazarAmulet',92,'shimmer'],['MechaMissile',95,'missile'],['Monstera',99,'sway'],
  ['MechaAntennae',100,'sway'],['Laser',101,'shimmer'],['Domino',102,'sway'],
  ['PharaohCrown',104,'shimmer'],['Totem',105,'sway'],['ElectricWeb',107,'electric'],
  ['Clay',110,'breathe'],['DeadLeaf',114,'sway'],['ParanormalGoggles',116,'shimmer'],
  ['Bean',117,'breathe'],['ChampionCrown',118,'shimmer'],
];
const mobs = [
  ['Cactus',2,'cactus'],['Centipede',12,'crawl'],['EvilCentipede',14,'crawl'],
  ['DesertCentipede',16,'crawl'],['Square',18,'spin'],['DarkLadybug',19,'walk'],
  ['YellowLadybug',20,'walk'],['Scorpion',22,'scorpion'],['FireAntBurrow',24,'nest'],
  ['Shell',28,'shell'],['Starfish',29,'breathe'],['Digger',32,'gear'],['Sponge',33,'breathe'],
  ['Leech',34,'crawl'],['Fly',42,'fly'],['Leafbug',43,'walk'],['Mantis',44,'mantis'],
  ['TermiteMound',49,'nest'],['Bush',51,'sway'],['Roach',52,'walk'],['Moth',53,'fly'],
  ['HelBeetle',55,'walk'],['Wasp',56,'fly'],['HelSpider',58,'walk'],
  ['HelCentipede',59,'crawl'],['HelWasp',61,'fly'],['NazarBeetle',67,'walk'],
  ['MechaWasp',71,'fly'],['MechaSpider',72,'walk'],['GoldenLeafbug',73,'walk'],
  ['MechaCrab',74,'crab'],['PharaohBeetle',78,'walk'],['Tomb',79,'tomb'],
  ['Silverfish',80,'crawl'],['Garbage',81,'still'],['DiverAnt',82,'walk'],['Ghost',83,'ghost'],
];
export function contentSlug(name) {
  return name.replace(/([a-z0-9])([A-Z])/g, '$1_$2').toLowerCase();
}
const define = (kind, entries) => Object.freeze(entries.map(([name, wikiId, animation]) => Object.freeze({
  name, key: contentSlug(name), wikiId, animation,
  asset: kind === 'petals' ? petalAssetFor(contentSlug(name),1) : `./assets/expansion/${kind}/${contentSlug(name)}.svg`,
})));
export const EXPANSION_PETALS = define('petals', petals);
export const EXPANSION_MOBS = define('mobs', mobs);
export const EXPANSION_MOB_PARTS = define('mobs', [
  ['CentipedeBody',13,'crawl'],['EvilCentipedeBody',15,'crawl'],['DesertCentipedeBody',17,'crawl'],
  ['LeechBody',35,'crawl'],['HelCentipedeBody',60,'crawl'],
]);
export const MJOLNIR_ASSET = './assets/petals/mjolnir.svg';
