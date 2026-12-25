// Walk the same six books and chapter boundaries as the interactive homepage.
import {readFileSync} from 'node:fs';
import {gunzipSync} from 'node:zlib';
import {gunzip} from '../pages/assets/inflate.js';
import assert from 'node:assert/strict';

const module=await WebAssembly.compile(readFileSync(process.argv[2]||'pages/assets/reader.wasm'));
async function mount(name){
 const {exports:r}=await WebAssembly.instantiate(module);
 const archive=readFileSync('pages/assets/'+name+'.gz'),pack=gunzipSync(archive);
 assert.deepEqual(Buffer.from(gunzip(archive)),pack);
 const at=Number(r.__heap_base.value);
 r.memory.grow(Math.max(0,Math.ceil((at+pack.length-r.memory.buffer.byteLength)/65536)));
 new Uint8Array(r.memory.buffer,at,pack.length).set(pack);
 assert(r.xb_load(at,pack.length));
 assert.equal(r.xb_value(8),6);
 return r;
}
const row=b=>141+b*109;
const canvas=r=>Buffer.from(new Uint8Array(r.memory.buffer,r.xb_draw(),48000));
function swap(a,b){
 const bytes=new Uint8Array(a.memory.buffer,a.xb_state(),a.xb_state_size());
 new Uint8Array(b.memory.buffer,b.xb_state(),bytes.length).set(bytes);
 assert(b.xb_restore());
}
const brief=await mount('shelf'),full=await mount('collection');
assert.deepEqual(canvas(brief),canvas(full));
for(let b=0;b<6;b++){
 assert(brief.xb_action(0,205,row(b)));
 assert.equal(brief.xb_value(1),b);
 const page=canvas(brief);
 swap(brief,full);
 assert.equal(full.xb_value(1),b);
 assert.deepEqual(canvas(full),page);
 for(const r of [brief,full])assert(r.xb_action(4,0,0));
}
for(let size=0;size<5;size++){
 const r=await mount('collection'),v=r.xb_value;
 let total=0;
 for(const [book,chapters] of [3,2,2,17,24,13].entries()){
  assert(r.xb_action(0,211,row(book)));
  assert.equal(v(1),book);
  assert.equal(v(9),chapters);
  assert(r.xb_action(0,227,375));
  assert(r.xb_action(0,132+size*70,581));
  assert.equal(v(6),size);
  let chapter=0,end=0;
  do{
   assert.equal(v(0),1);
   if(v(2)!==chapter){
    assert.equal(v(2),++chapter);
    end=0;
   }
   assert.equal(v(3),end);
   end=v(10);
   assert(end>v(3)&&end<=v(11));
   if(v(4)+1===v(5))assert.equal(end,v(11));
   if(!v(4)||v(4)+1===v(5))assert(canvas(r).some(Boolean));
   total++;
  }while(r.xb_action(2,0,0));
  assert.equal(chapter,chapters-1);
  assert.equal(v(14),100);
  assert(r.xb_action(4,0,0));
 }
 console.log('PASS six books, 61 sections at',v(17),'px,',total,'pages');
}
