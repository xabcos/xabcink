// Render only the public sample pack with the same reader that runs in the preview.
import {readFileSync, writeFileSync} from 'node:fs';
import {execFileSync} from 'node:child_process';
import {deflateSync, gunzipSync, crc32} from 'node:zlib';
import {createHash} from 'node:crypto';
execFileSync('python3',['tools/release.py']);
const wasm=readFileSync('out/reader.wasm');
const {instance:{exports:r}}=await WebAssembly.instantiate(wasm);
const books=readFileSync('out/sample.xb'),base=Number(r.__heap_base.value);
r.memory.grow(Math.max(0,Math.ceil((base+books.length-r.memory.buffer.byteLength)/65536)));
new Uint8Array(r.memory.buffer,base,books.length).set(books);
if(!r.xb_load(base,books.length)||r.xb_value(8)!==3)throw Error('Expected three sample books');
const u32=n=>{const b=Buffer.alloc(4);b.writeUInt32BE(n);return b};
function chunk(type,data){
 const body=Buffer.concat([Buffer.from(type),data]);
 return Buffer.concat([u32(data.length),body,u32(crc32(body))])
}
function poster(){
 if(!r.xb_action(3,0,0)||r.xb_value(0)!==1)throw Error('Expected a reading page');
 const bits=new Uint8Array(r.memory.buffer,r.xb_draw(),48000);
 const rows=Buffer.alloc(61*800);
 for(let y=0;y<800;y++)rows.set(bits.subarray(y*60,(y+1)*60),y*61+1);
 writeFileSync('pages/assets/read.png',Buffer.concat([
  Buffer.from('89504e470d0a1a0a','hex'),chunk('IHDR',Buffer.concat([u32(480),u32(800),Buffer.from([1,3,0,0,0])])),
  chunk('PLTE',Buffer.from([234,234,222,26,27,23])),chunk('IDAT',deflateSync(rows,{level:9})),chunk('IEND',Buffer.alloc(0))]))
}

const demo=readFileSync('out/xabcink.html','utf8');
for(const payload of [books,wasm])if(!demo.includes(payload.toString('base64')))throw Error('Rebuild preview');
for(const asset of ['device.css','reader.js'])if(!demo.includes(readFileSync('src/'+asset,'utf8').trimEnd()))throw Error('Rebuild preview');
const credits=demo.match(/<!-- (Noto CJK [\s\S]*?) -->\s*$/);
if(!credits)throw Error('Missing font licenses');
for(const asset of ['device.css','reader.js'])writeFileSync('pages/assets/'+asset,readFileSync('src/'+asset));
poster();
writeFileSync('pages/assets/reader.wasm',wasm);
// Website-only editions. Never publish out/private.xb or scan arbitrary EPUBs.
for(const [name,digest] of Object.entries({
 shelf:'a40c118c7999222111efd56b3649ba053a45a0bfea50366ab7a260011d33223a',
 collection:'cc4cd5ac3013c8e1ddfdd1004ef3d8206d16502ebd181de77008de0a74090a26'
})){
 const target='pages/assets/'+name+'.gz';
 const archive=readFileSync(process.argv.includes('--collection')?'out/'+name+'.gz':target);
 const payload=gunzipSync(archive);
 if(createHash('sha256').update(payload).digest('hex')!==digest)throw Error('Unexpected '+name+' archive');
 const count=payload.readUInt32LE(8);
 if(count!==6||payload.readUInt32LE(44)!==4)throw Error('Expected six website titles');
 if(process.argv.includes('--collection'))writeFileSync(target,archive);
}
writeFileSync('pages/assets/fonts.txt',credits[1]+'\n');
