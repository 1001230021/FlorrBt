import { recordRenderPreparationCost } from './render_timing.js';
// 地图、贴图及小地图共用准备预算；异步 I/O 不占住后续任务。
export function createPreparationQueue({ clock = () => performance.now(),
  schedule = run => typeof requestAnimationFrame === 'function' ? requestAnimationFrame(run) : setTimeout(run, 0),
  budgetMs = 2, maxSteps = 64 } = {}) {
  const jobs = [];
  let scheduled = false, busy = false, nextOrder = 0, interactive = false, waiting = 0;
  function pump() {
    if (scheduled || busy || !jobs.length) return;
    scheduled = true;
    schedule(() => {
      scheduled = false; busy = true;
      const started = clock(); let steps = 0;
      while (jobs.length && steps++ < maxSteps && (steps === 1 || clock() - started < (interactive ? Math.min(1, budgetMs) : budgetMs))) {
        jobs.sort((a,b) => b.priority - a.priority || a.order - b.order);
        const job = jobs.shift();
        try {
          if (!job.valid()) { job.iterator.return?.(); job.resolve(undefined); continue; }
          const step = job.iterator.next(job.value); job.value = undefined;
          if (step.done) job.resolve(step.value);
          else if (step.value && typeof step.value.then === 'function') {
            waiting++;
            Promise.resolve(step.value).then(value => { waiting--; job.value = value; job.order = nextOrder++; jobs.push(job); pump(); },
              error => { waiting--; try { job.iterator.return?.(); } finally { job.reject(error); } });
          } else { job.order = nextOrder++; jobs.push(job); }
        } catch (error) { job.reject(error); }
      }
      recordRenderPreparationCost(clock()-started);
      busy = false; pump();
    });
  }
  return {
    enqueue(work, { priority = 0, valid = () => true } = {}) {
      const iterator = typeof work?.next === 'function' ? work : (function*(){ return yield work(); })();
      return new Promise((resolve,reject) => { jobs.push({iterator,priority,valid,resolve,reject,order:nextOrder++}); pump(); });
    },
    setInteractive(value) { interactive = !!value; },
    get pending() { return jobs.length+waiting; },
    get busy() { return jobs.length+waiting>0; },
  };
}
export const preparationQueue = createPreparationQueue();
export const enqueuePreparation = (work, options) => preparationQueue.enqueue(work, options);
