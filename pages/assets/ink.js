'use strict';
const byId=id=>document.getElementById(id);
const link='https://store.xabclabs.com/products/xabcink';
function theme(dark){root.toggleAttribute('data-dark',dark);byId('theme').setAttribute('aria-pressed',String(dark))}
theme(root.hasAttribute('data-dark'));
scheme.addEventListener('change',()=>{if(!prefs.get('theme'))theme(scheme.matches)});
byId('theme').onclick=()=>{const dark=!root.hasAttribute('data-dark');theme(dark);prefs.put('theme',dark?'dark':'light')};
let en=prefs.get('lang')==='en',product;
const actions=document.querySelectorAll('.purchase');
function offer(){
 const ready=product?.availability==='available'&&product.sale_mode==='store_checkout'&&product.max_qty>0;
 for(const a of actions){
   a.href=link+(ready?'?buy=1':'');
   a.querySelector('span').textContent=ready?(en?'Buy':'购买'):(en?'View in Store':'前往商店');
   a.querySelector('strong').textContent=ready?'¥'+(product.fen/100).toFixed(product.fen%100?2:0):'';
 }
}
function translate(){
 root.lang=en?'en':'zh-Hans';
 paper.lang=root.lang;
 document.title=en?'XABCInk · A page of your own':'XABCInk · 把整页留给书';
 reader.describe();
 for(const node of document.querySelectorAll('[data-en]')){
   node.dataset.zh??=node.textContent;
   node.textContent=en?node.dataset.en:node.dataset.zh;
 }
 for(const a of document.querySelectorAll('[data-en-href]')){
   a.dataset.zhHref??=a.href;
   a.href=en?a.dataset.enHref:a.dataset.zhHref;
 }
 byId('lang').textContent=en?'中文':'EN';byId('lang').lang=en?'zh':'en';
 byId('lang').setAttribute('aria-label',en?'切换到中文':'English');
 byId('theme').title=en?'Toggle dark mode':'切换浅色和深色';
 byId('theme').setAttribute('aria-label',byId('theme').title);
 readerLabels();
 offer();
}
byId('lang').onclick=()=>{en=!en;prefs.put('lang',en?'en':'zh');translate()};
async function load(){
 const control=new AbortController(),timer=setTimeout(()=>control.abort(),5000);
 try{
   const response=await fetch('https://store.xabclabs.com/api/products/xabcink',{credentials:'omit',cache:'no-store',redirect:'error',signal:control.signal});
   if(!response.ok)throw Error();
   const {mode,product:p}=await response.json();
   if(mode!=='production'||p?.sku!=='xabcink'||p.kind!=='file'||!Number.isSafeInteger(p.fen)||p.fen<=0)throw Error();
   product=p;
 }catch{product=null}
 finally{clearTimeout(timer);offer()}
}
load();
addEventListener('pageshow',event=>{if(event.persisted)load()});
const ns='http://www.w3.org/2000/svg',sea=document.createElementNS(ns,'svg');
sea.setAttribute('viewBox','0 0 1440 240');sea.setAttribute('preserveAspectRatio','none');
for(let i=0;i<36;i++){
 const line=document.createElementNS(ns,'path'),y=50+i*5;
 line.setAttribute('d',`M-5 ${y} C270 ${y-42+i*3},382 ${y+164-i*4},730 ${y+79-i*2} S1100 ${y-105+i*6},1450 ${y-35+i*2.3}`);
 sea.append(line);
}
document.querySelector('.sea').append(sea);

// Use the first rendered page as the poster until the real reader has drawn.
const paper=byId('paper'),power=byId('power'),zoom=byId('zoom'),glass=paper.parentNode;
const hints={
 0:['轻点书名开始阅读','Tap a title to read'],
 1:['点两侧翻页，点中央打开菜单','Tap the sides to turn pages, the center for the menu'],
 2:['选择字号，或返回书架','Choose a size or return to the shelf'],
 3:['轻点章节跳转','Tap a chapter to read'],
 4:['按电源键或点屏幕唤醒','Press power or tap to wake'],
 5:['轻点底部返回书架','Tap the bottom to return'],
 6:['轻点空白处返回','Tap outside to return'],
 7:['仅在试读中模拟删除','Preview only, no files are deleted'],
 book:['正在打开全书…','Opening book…'],
 loading:['正在打开试读…','Opening reader…'],
 error:['加载失败，点屏幕重试','Tap the screen to retry']
};
let view=1;
function readerLabels(){
 byId('books').title=en?'Bookshelf':'试读书架';
 byId('books').setAttribute('aria-label',byId('books').title);
 const labels={power:view===4?['唤醒','Wake']:['休眠','Sleep'],expand:['放大试读','Enlarge reader'],shrink:['收起试读','Close enlarged view']};
 for(const [id,pair] of Object.entries(labels)){
  const button=byId(id);
  button.title=pair[Number(en)];
  button.setAttribute('aria-label',button.title);
 }
 zoom.setAttribute('aria-label',byId('expand').title);
 const hint=(hints[view]||hints[6])[Number(en)];
 byId('hint').textContent=hint;
 byId('notice').textContent=typeof view==='string'?hint:'';
}

async function asset(name){
 const control=new AbortController(),parts=[];
 let timer;
 function watch(){
  clearTimeout(timer);
  timer=setTimeout(()=>control.abort(),15000);
 }
 // Abort a stalled transfer, never a slow one that is still making progress.
 try{
  watch();
  const res=await fetch('/assets/'+name+(name==='reader.wasm'?'?v=4':'?v=3'),{credentials:'omit',signal:control.signal});
  if(!res.ok)throw Error(name);
  const stream=res.body.getReader();
  for(;;){
   watch();
   const {value,done}=await stream.read();
   if(done)break;
   parts.push(value);
  }
 }finally{clearTimeout(timer)}
 const data=new Blob(parts);
 if(name.endsWith('.gz')){
  // Some hosts apply Content-Encoding and the browser decompresses for us.
  const head=new Uint8Array(await data.slice(0,2).arrayBuffer());
  if(head[0]===31&&head[1]===139){
   if(typeof DecompressionStream!=='function'){
    const {gunzip}=await import('./inflate.js?v=3');
    return gunzip(new Uint8Array(await data.arrayBuffer()));
   }
   const stream=data.stream().pipeThrough(new DecompressionStream('gzip'));
   return new Uint8Array(await new Response(stream).arrayBuffer());
  }
 }
 return new Uint8Array(await data.arrayBuffer());
}
const reader=createReader(paper,{
 openPage:true,
 library:{key:'xabcink.collection.1',previous:'xabcink.4.1482945903',load:()=>asset('collection.gz')},
 source:(_,small)=>Promise.all([asset('reader.wasm'),asset(small?'shelf.gz':'collection.gz')]),
 changed(mode){
  byId('screen').hidden=true;
  if(view!==mode){view=mode;readerLabels()}
 },
 waiting(book){view=book?'book':'loading';readerLabels()},
 failed(){view='error';readerLabels()}
});
translate();
if('IntersectionObserver' in window){
 const observer=new IntersectionObserver(entries=>{
  if(entries.some(entry=>entry.isIntersecting)){observer.disconnect();reader.prepare()}
 });
 observer.observe(paper);
}else reader.prepare();

byId('books').onclick=async()=>{
 const stage=paper.closest('.stage');
 const target=stage.offsetHeight<=innerHeight?stage:paper;
 target.scrollIntoView({
  block:target.offsetHeight>innerHeight?'start':'nearest',
  behavior:matchMedia('(prefers-reduced-motion: reduce)').matches?'auto':'smooth'
 });
 await reader.prepare();
 if(!document.body.dataset.view)return;
 for(let i=0;i<3;i++){
  reader.act(4);
  if(reader.value(0)===0)break;
 }
 paper.focus({preventScroll:true});
};
power.onclick=()=>reader.act(5);
paper.addEventListener('keydown',event=>{
 if(event.metaKey||event.ctrlKey||event.altKey)return;
 if(event.key==='Escape'&&zoom.open)return;
 const key={ArrowLeft:1,ArrowUp:1,PageUp:1,ArrowRight:2,ArrowDown:2,PageDown:2,' ':2,Enter:3,Escape:4,s:5,S:5}[event.key];
 if(key){event.preventDefault();if(!event.repeat)reader.act(key)}
});
byId('expand').onclick=()=>{
 zoom.prepend(glass);
 zoom.showModal();
 paper.focus({preventScroll:true});
 reader.prepare();
};
byId('shrink').onclick=()=>zoom.close();
zoom.onclick=e=>{if(e.target===zoom)zoom.close()};
zoom.onclose=()=>{
 power.before(glass);
 byId('expand').focus({preventScroll:true});
};
