// Consume the native SD renderer as a stream. Never save page images.
const fs = require("node:fs");
const {strict: assert} = require("node:assert");
const wasm = new WebAssembly.Module(fs.readFileSync("out/reader.wasm"));
const x = new WebAssembly.Instance(wasm).exports;
const pack = fs.readFileSync(process.argv[2]);
const at = Number(x.__heap_base.value);
x.memory.grow(Math.ceil((at + pack.length) / 65536));
new Uint8Array(x.memory.buffer, at, pack.length).set(pack);
assert(x.xb_load(at, pack.length));
const input = Buffer.alloc(48000);
let count = 0, different = 0;
function frame() {
  const web = Buffer.from(x.memory.buffer, x.xb_draw(), 48000);
  let received = 0;
  while(received < input.length) {
    const bytes = fs.readSync(0, input, received, input.length-received);
    assert(bytes, "Native renderer stopped early");
    received += bytes;
  }
  count++;
  if (!web.equals(input)) {
    if (different < 6) console.error("Frame differs", count, x.xb_value(1), x.xb_value(2), x.xb_value(4));
    different++;
  }
}
function press(k, a=0, b=0){assert(x.xb_action(k,a,b))}
for(let mode=0;mode<2;mode++){
assert(x.xb_load(at, pack.length));
for(let book=0;book<3;book++){
  frame();press(3);
  if(mode&&book===0)press(0,220,766);
  for(let n=0;n<5;n++){
    press(0,240,320);press(0,132+70*n,581);
    while(x.xb_action(1,0,0)){}
    do {frame()} while(x.xb_action(2,0,0));
  }
  press(4);press(2);
}
}
assert.equal(fs.readSync(0,input,0,1),0);
console.log(count,"native and WebAssembly frames compared;",different,"different");
assert.equal(different,0);
