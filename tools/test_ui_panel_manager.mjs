import assert from 'node:assert/strict';
import { UiPanel, UiPanelManager } from '../web/src/ui_panel.js';

const manager=new UiPanelManager(),target=new EventTarget(),state={a:false,b:false};
const root=()=>({classList:{toggle(){}},setAttribute(){},inert:true});
const a=new UiPanel({id:'a',root:root(),state,stateKey:'a',manager,animate:false});
const b=new UiPanel({id:'b',root:root(),state,stateKey:'b',manager,group:'utility',exclusive:false,animate:false});
const escape=()=>{const event=new Event('keydown',{cancelable:true});Object.defineProperty(event,'key',{value:'Escape'});target.dispatchEvent(event);return event.defaultPrevented;};
manager.bindEscape({target});
assert.equal(escape(),false,'empty manager leaves default bindings alone');
manager.closeAll();a.toggle(false);b.toggle(false);
assert.equal(manager.isAnyOpen('main'),false,'initialization/forced close cannot open panels');
a.setOpen(true);b.setOpen(true);
const repeat = new Event('keydown', {cancelable:true});
Object.defineProperties(repeat, {key:{value:'Escape'},repeat:{value:true}});
target.dispatchEvent(repeat);
assert.equal(a.isOpen(),true);assert.equal(b.isOpen(),true,'holding Escape cannot close several layers');
assert.equal(escape(),true);assert.equal(b.isOpen(),false);assert.equal(a.isOpen(),true);
let nested=true;
manager.registerDismissable({id:'nested',priority:80,isOpen:()=>nested,dismiss:()=>{nested=false;}});
escape();assert.equal(nested,false);assert.equal(a.isOpen(),true);
escape();assert.equal(a.isOpen(),false);
let detail=true;
a.onDismiss=()=>{if(!detail)return false;detail=false;return true;};
a.setOpen(true);escape();assert.equal(detail,false);assert.equal(a.isOpen(),true);
escape();assert.equal(a.isOpen(),false);
let mandatory=true;
manager.registerDismissable({id:'required',isOpen:()=>mandatory,canDismiss:()=>false,dismiss:()=>{mandatory=false;}});
assert.equal(escape(),true);assert.equal(mandatory,true,'required flow consumes Escape without bypassing it');
manager.unbindEscape();
const originalStyle = Object.getOwnPropertyDescriptor(globalThis, 'getComputedStyle');
try {
  globalThis.getComputedStyle = root => ({zIndex:String(root.z)});
  const layers = new UiPanelManager();
  let base = true, menu = true, tooltip = true;
  const menuRoot = {z:70,parentElement:{z:67}};
  layers.registerDismissable({id:'base',root:{z:65},isOpen:()=>base,dismiss:()=>{base=false;}});
  layers.registerDismissable({id:'menu',root:()=>menuRoot,isOpen:()=>menu,dismiss:()=>{menu=false;}});
  layers.registerDismissable({id:'tooltip',root:{z:90},isOpen:()=>tooltip,dismiss:()=>{tooltip=false;}});
  layers.noteOpen('base');
  layers.closeTop(); assert.equal(tooltip,false); assert.equal(menu,true);
  layers.closeTop(); assert.equal(menu,false); assert.equal(base,true);
  layers.closeTop(); assert.equal(base,false);
} finally {
  if (originalStyle) Object.defineProperty(globalThis, 'getComputedStyle', originalStyle);
  else delete globalThis.getComputedStyle;
}
console.log('PASS panel manager: passive initialization, forced close, opening order, nested dismissal and mandatory flow');
