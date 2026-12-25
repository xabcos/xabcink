'use strict';
// Shared by the site and the self-contained offline preview.
function createReader(paper,{source,openPage=false,changed,waiting,failed,unsaved,library}){
 const decode=s=>Uint8Array.from(atob(s),c=>c.charCodeAt(0));
 let xb,cache,loading,pending,retry=false,removed=false,ctx,buffer;
 let module,small=false,download,nextAction;
 const value=n=>xb.xb_value(n);

 function describe(){
  const en=paper.lang==='en';
  if(!xb){paper.setAttribute('aria-label',en?'Reading':'阅读');return}
  const mode=value(0),footer=mode===1&&!!value(16);
  const names=en?['Bookshelf','Reading','Reading options','Contents','Sleep','Wireless transfer','Manage book','Confirm deletion','Deleting','Deletion failed']:
                 ['书架','阅读','阅读选项','章节目录','休眠','无线传书','书籍管理','确认删除','删除中','删除失败'];
  let label=names[mode];
  if(mode===0&&value(8)>0)label+=en?' · Book '+(value(1)+1)+' of '+value(8)+'. Use the arrow keys to select and Enter to open.':
                                 ' · 已选第 '+(value(1)+1)+' 本，共 '+value(8)+' 本，方向键选择，回车打开';
  if(mode===1){
   if(en)label+=footer?' · Page '+(value(4)+1)+' of '+value(5)+' in this chapter. Tap the bottom to hide progress.':' · Full screen. Tap the bottom to show progress.';
   else label+=footer?' · 本章第 '+(value(4)+1)+' 页，共 '+value(5)+' 页，点底边隐藏进度':' · 全屏阅读，点底边显示进度';
  }
  paper.setAttribute('aria-label',label);
 }
 function draw(){
  const bits=new Uint8Array(xb.memory.buffer,xb.xb_draw(),48000),pixels=buffer.data;
  let p=0;
  for(const byte of bits)for(let mask=128;mask;mask>>=1){
   const ink=byte&mask;
   pixels[p++]=ink?26:234;pixels[p++]=ink?27:234;pixels[p++]=ink?23:222;pixels[p++]=255;
  }
  ctx.putImageData(buffer,0,0);
  const mode=value(0),footer=mode===1&&!!value(16);
  describe();
  document.body.dataset.view=mode;
  document.body.dataset.footer=footer?'visible':'hidden';
  changed?.(mode);
 }

 function state(){
  return new Uint8Array(xb.memory.buffer,xb.xb_state(),xb.xb_state_size());
 }
 function save(){
  if(removed)return;
  try{localStorage.setItem(cache,btoa(String.fromCharCode(...state())))}catch{unsaved?.()}
 }
 function restore(engine,bytes){
  if(bytes.length!==engine.xb_state_size())return false;
  new Uint8Array(engine.memory.buffer,engine.xb_state(),bytes.length).set(bytes);
  return !!engine.xb_restore();
 }
 async function mount(books){
  const {exports:engine}=await WebAssembly.instantiate(module);
  const at=Number(engine.__heap_base.value);
  const extra=at+books.length-engine.memory.buffer.byteLength;
  if(extra>0)engine.memory.grow(Math.ceil(extra/65536));
  new Uint8Array(engine.memory.buffer,at,books.length).set(books);
  if(!engine.xb_load(at,books.length))throw Error('无效的试读书架');
  return engine;
 }
 async function start(){
  let saved;
  if(library){
   try{saved=localStorage.getItem(library.key)}catch{}
   small=!saved;
  }
  const [wasm,books]=await source(decode,small);
  module=await WebAssembly.compile(wasm);
  const engine=await mount(books);
  const key='.4.'+engine.xb_value(15);
  cache=library&&!small?library.key:'xabcink'+key;
  let restored=false;
  try{
   const old=saved||localStorage.getItem(cache)||localStorage.getItem('xabcbook'+key)
             ||(library&&localStorage.getItem(library.previous));
   if(old)restored=restore(engine,decode(old));
  }catch{}
  // The poster only represents the first page. Never apply a tap to a different, saved page.
  if(restored)pending=null;
  else if(openPage)engine.xb_action(3,0,0);
  ctx=paper.getContext('2d',{alpha:false});
  buffer=ctx.createImageData(480,800);
  xb=engine;
  draw();
  if(cover())fetchLibrary();
 }

 // Only the first gesture can turn a page during a cold start. A retry only reloads.
 function prepare(){
  if(loading)return loading;
  paper.setAttribute('aria-busy','true');
  if(retry)waiting?.();
  const slow=retry?null:setTimeout(()=>waiting?.(),250);
  loading=start().then(()=>{
   if(pending)act(...pending);
  }).catch(error=>{
   loading=xb=null;
   retry=true;
   failed(error);
  }).finally(()=>{
   clearTimeout(slow);
   pending=null;
   paper.removeAttribute('aria-busy');
  });
  return loading;
 }
 // Stage a complete collection separately. Keep the current shelf usable if the network fails.
 function cover(){return small&&value(0)===1&&value(2)===0&&value(11)===1}
 function fetchLibrary(){
  if(!download)download=library.load().then(mount).catch(()=>{download=null;return null});
  return download;
 }
 async function openLibrary(action){
  nextAction=action;
  paper.setAttribute('aria-busy','true');
  const slow=setTimeout(()=>{if(nextAction===action)waiting?.(true)},250);
  const engine=await fetchLibrary();
  clearTimeout(slow);
  if(nextAction!==action)return;
  paper.removeAttribute('aria-busy');
  if(!engine||!restore(engine,state())){
   download=null;
   failed();
   return;
  }
  nextAction=null;
  small=false;
  xb=engine;
  cache=library.key;
  download=null;
  draw();
  act(...action);
  save();
 }
 function act(kind,x=0,y=0){
  if(!xb){
   if(!retry)pending??=[kind,x,y];
   prepare();
   return;
  }
  if(nextAction){
   // A tap anywhere retries the same turn or long press, exactly once.
   if(kind!==4&&kind!==5){
    if(!download)openLibrary(nextAction);
    return;
   }
   nextAction=null;
   paper.removeAttribute('aria-busy');
   changed?.(value(0));
  }
  if((cover()&&kind!==4&&kind!==5)||(small&&kind===7)){
   openLibrary([kind,x,y]);
   return;
  }
  if(!xb.xb_action(kind,x,y))return;
  if(value(0)===8){removed=true;xb.xb_preview_remove(Number(xb.__heap_base.value))}
  draw();
  save();
  if(cover())fetchLibrary();
 }

 let drag,timer;
 function point(e){
  const r=paper.getBoundingClientRect();
  return [Math.floor(480*(e.clientX-r.left)/r.width),Math.floor(800*(e.clientY-r.top)/r.height)];
 }
 function cancel(){clearTimeout(timer);drag=null}
 function viewport(){
  const magnified=window.visualViewport.scale>1.01;
  paper.classList.toggle('magnified',magnified);
  if(magnified)cancel();
 }
 if(window.visualViewport){
  viewport();
  window.visualViewport.addEventListener('resize',viewport);
 }
 paper.oncontextmenu=e=>e.preventDefault();
 paper.onpointerdown=e=>{
  cancel();
  if(!e.isPrimary||e.button!==0)return;
  drag=point(e);
  if(e.isTrusted)paper.setPointerCapture(e.pointerId);
  if(xb&&value(0)===0)timer=setTimeout(()=>{
   const [x,y]=drag;drag=null;act(7,x,y);
  },950);
 };
 paper.onpointermove=e=>{
  if(!drag||!e.isPrimary)return;
  const [x,y]=point(e);
  if(Math.abs(x-drag[0])>24||Math.abs(y-drag[1])>24)clearTimeout(timer);
 };
 paper.onpointercancel=paper.onlostpointercapture=cancel;
 paper.onpointerup=e=>{
  if(!drag||!e.isPrimary)return;
  const [x,y]=point(e),dx=x-drag[0],dy=y-drag[1];
  cancel();
  if(!paper.classList.contains('magnified')&&Math.abs(dx)>80&&Math.abs(dx)>Math.abs(dy))act(dx<0?2:1);
  else if(Math.abs(dx)<42&&Math.abs(dy)<42)act(0,x,y);
 };
 return {prepare,act,value,describe,get key(){return cache}};
}
