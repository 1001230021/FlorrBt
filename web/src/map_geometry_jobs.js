import { deriveMapSteps } from './map_geometry.js';
import { enqueuePreparation } from './preparation_queue.js';
import { unpackMapGeometry } from './packed_map_geometry.js';

let worker, failed = false, nextId = 1, active = null;
const waiting = [];
function fallback(job) { enqueuePreparation(deriveMapSteps(job.input), {priority:5,valid:job.valid}).then(job.resolve,job.reject); }
function getWorker() {
  if (failed || typeof Worker !== 'function') return null;
  if (!worker) {
    try {
      worker = new Worker(new URL('./map_geometry_worker.js', import.meta.url), {type:'module'});
      worker.onmessage = ({data}) => {
        const job = active; if (!job || job.id!==data.id) return;
        active=null;
        if (data.error) job.reject(new Error(data.error));
        else job.resolve(job.valid() ? unpackMapGeometry(data.result) : undefined);
        dispatch();
      };
      worker.onerror = () => {
        failed = true; worker.terminate(); worker = null;
        if(active){fallback(active);active=null;}
        while(waiting.length)fallback(waiting.shift());
      };
    } catch { failed = true; worker = null; }
  }
  return worker;
}
// 一次只复制一个任务给 Worker；快速切图时先丢弃已经过期的排队输入。
function dispatch() {
  if(active)return;
  while(waiting.length) {
    const job=waiting.shift();
    if(!job.valid()){job.resolve(undefined);continue;}
    const target=getWorker();
    if(!target){fallback(job);continue;}
    active=job;
    try{target.postMessage({id:job.id,input:job.input});return;}
    catch{active=null;fallback(job);}
  }
}
export function prepareMapGeometry(input, {valid = () => true} = {}) {
  return new Promise((resolve,reject) => {
    waiting.push({id:nextId++,input,valid,resolve,reject});dispatch();
  });
}
