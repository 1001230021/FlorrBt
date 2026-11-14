// Worker 传递紧凑数值缓冲；主线程按需读取，避免一次复制数十万个坐标对象。
function sequence(length, read) {
  const value={length,at(index){return index>=0 && index<length?read(index):undefined;},
    *[Symbol.iterator](){for(let i=0;i<length;i++)yield read(i);},
    slice(start=0,end=length){const first=Math.max(0,start<0?length+start:start),last=Math.min(length,end<0?length+end:end);return sequence(Math.max(0,last-first),i=>read(first+i));},
  };
  return new Proxy(value,{get(target,key,receiver){
    if(typeof key==='string' && /^(0|[1-9]\d*)$/.test(key))return target.at(Number(key));
    return Reflect.get(target,key,receiver);
  }});
}
export function packMapGeometry(result) {
  const walls=result.collisionWalls;
  const bounds=new Float64Array(walls.length*4),flags=new Uint8Array(walls.length),offsets=new Uint32Array(walls.length+1);
  let count=0;
  for(let i=0;i<walls.length;i++){offsets[i]=count;count+=walls[i].vertices.length;}
  offsets[walls.length]=count;
  const vertices=new Float64Array(count*2);
  for(let i=0;i<walls.length;i++) {
    const wall=walls[i];bounds.set([wall.minX,wall.minY,wall.maxX,wall.maxY],i*4);
    flags[i]=(wall.closed?1:0)|(wall.shortcut?2:0);
    for(let p=0;p<wall.vertices.length;p++)vertices.set([wall.vertices[p].x,wall.vertices[p].y],(offsets[i]+p)*2);
  }
  const cells=new Uint32Array(result.minimapCollisionCells.length*2);
  result.minimapCollisionCells.forEach((cell,i)=>cells.set([cell.x,cell.y],i*2));
  const difficulty=new Float64Array(result.spawnDifficultyCells.length*3);
  result.spawnDifficultyCells.forEach((cell,i)=>difficulty.set([cell.x,cell.y,cell.difficulty],i*3));
  return {packed:true,bounds,flags,offsets,vertices,cells,difficulty};
}
export function unpackMapGeometry(data) {
  if(!data?.packed)return data;
  const {bounds,flags,offsets,vertices,cells,difficulty}=data;
  return {
    collisionWalls:sequence(flags.length,i=>({minX:bounds[i*4],minY:bounds[i*4+1],maxX:bounds[i*4+2],maxY:bounds[i*4+3],
      closed:!!(flags[i]&1),shortcut:!!(flags[i]&2),
      get vertices(){return Array.from({length:offsets[i+1]-offsets[i]},(_,p)=>({x:vertices[(offsets[i]+p)*2],y:vertices[(offsets[i]+p)*2+1]}));}
    })),
    minimapCollisionCells:sequence(cells.length/2,i=>({x:cells[i*2],y:cells[i*2+1]})),
    spawnDifficultyCells:sequence(difficulty.length/3,i=>({x:difficulty[i*3],y:difficulty[i*3+1],difficulty:difficulty[i*3+2]})),
  };
}
