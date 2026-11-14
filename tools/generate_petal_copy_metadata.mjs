import {readdir,readFile,writeFile} from 'node:fs/promises';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
const root=fileURLToPath(new URL('../web/',import.meta.url));
const values={};
async function scan(dir) {
  for(const entry of await readdir(dir,{withFileTypes:true})) {
    const full=path.join(dir,entry.name);
    if(entry.isDirectory())await scan(full);
    else if(entry.name.endsWith('.svg')) {
      const text=await readFile(full,'utf8'),match=/data-copy-distance\s*=\s*["']?([\d.]+)/.exec(text);
      const value=Number(match?.[1]);
      if(Number.isFinite(value)&&value>0)values['./'+path.relative(root,full).replaceAll('\\','/')]=value;
    }
  }
}
await scan(path.join(root,'assets'));
const output='// 由 tools/generate_petal_copy_metadata.mjs 从原 SVG 生成，避免启动时逐个请求素材。\n'+
  'export const PETAL_COPY_DISTANCES = Object.freeze('+JSON.stringify(Object.fromEntries(Object.entries(values).sort()),null,2)+');\n';
const file=path.join(root,'src/generated_petal_copy_metadata.js');
if(process.argv.includes('--check')) {
  if(await readFile(file,'utf8')!==output)throw new Error('Petal copy metadata needs regeneration');
} else await writeFile(file,output);
console.log(`PASS petal copy metadata: ${Object.keys(values).length} positive SVG overrides`);
