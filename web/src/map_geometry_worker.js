import { deriveMapSteps } from './map_geometry.js';
import { packMapGeometry } from './packed_map_geometry.js';
self.onmessage = ({data}) => {
  try {
    const iterator = deriveMapSteps(data.input);
    let step;
    do { step = iterator.next(); } while (!step.done);
    const result=packMapGeometry(step.value);
    self.postMessage({id:data.id,result},Object.values(result).filter(value=>ArrayBuffer.isView(value)).map(value=>value.buffer));
  } catch (error) { self.postMessage({id:data.id,error:String(error?.message || error)}); }
};
