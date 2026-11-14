import assert from 'node:assert/strict';
import vm from 'node:vm';
import {readFileSync} from 'node:fs';
const source=readFileSync(new URL('../web/src/game.js',import.meta.url),'utf8');
const code=source.match(/function loadLoginMap\(\) \{[\s\S]*?^\}/m)[0];
let loading=true,disposed=0,loads=0;
const state={authenticated:false,mapLoadPromise:{},loginMapName:'waiting_room'};
const scope={state,URLSearchParams,Promise,window:{location:{search:''}},criticalAssetsPromise:Promise.resolve(),
  defaultMapName:'garden',applyLoginMapView(){},setLoadingScreenVisible:value=>loading=value,
  ui:{mapRenderer:{dispose(){disposed++;state.mapLoadPromise=null;}}},loadMap(){loads++;return Promise.resolve('map');}};
const run=vm.runInNewContext(`(${code})`,scope);
await run();assert.equal(disposed,1);assert.equal(loads,0);assert.equal(loading,false);
state.authenticated=true;await run();assert.equal(disposed,1);
state.authenticated=false;scope.window.location.search='?bench=20';await run();assert.equal(loads,1);
scope.window.location.search='';loading=true;
let finish;scope.criticalAssetsPromise=new Promise(resolve=>finish=resolve);
const pending=run();state.authenticated=true;state.mapLoadPromise={};finish();await pending;
assert.equal(loading,true,'late menu completion cannot hide the next scene loader');
console.log('PASS menu avoids map work, disconnect clears Loading, benchmark keeps its map, and newer scene retains loader ownership');
