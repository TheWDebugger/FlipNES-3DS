// Headless runner for the ORIGINAL FlipNES JavaScript, used as ground truth for the C++ port.
// usage: node run_ref.js rom.nes frames out_prefix [inputScript]
// writes out_prefix.trace (one line per frame) and out_prefix.audio (float32 samples)
const fs = require('fs'), vm = require('vm');

const store = new Map();
globalThis.localStorage = {
  getItem: k => store.has(k) ? store.get(k) : null,
  setItem: (k, v) => store.set(k, String(v)),
  removeItem: k => store.delete(k)
};
const VALUES = { '#tof': '-2.5', '#trm': '0', '#tsp': '1', '#gfr': '2', 'tr2': '' };
function mkEl(id) {
  const target = function () {};
  const props = { options: new Proxy([], { get: (t, k) => (typeof k === 'string' && /^\d+$/.test(k)) ? mkEl('opt') : t[k] }) };
  return new Proxy(target, {
    get(t, k) {
      if (k === Symbol.toPrimitive) return () => '';
      if (k === 'then') return undefined;
      if (k in props) return props[k];
      if (k === 'value') return VALUES[id] !== undefined ? VALUES[id] : '';
      if (k === 'checked') return true;
      if (k === 'width') return 256;
      if (k === 'height') return 240;
      if (k === 'getContext') return () => new Proxy({
        createImageData: (w, h) => ({ data: new Uint8ClampedArray(w * h * 4), width: w, height: h }),
        getImageData: () => ({ data: new Uint8ClampedArray(4) })
      }, { get: (t, k2) => k2 in t ? t[k2] : () => {}, set: () => true });
      if (k === 'getAttribute') return () => 'false';
      if (k === 'classList') return { add() {}, remove() {}, toggle() {}, contains: () => false };
      if (k === 'style') return new Proxy({}, { get: () => () => {}, set: () => true });
      if (k === 'querySelector') return () => mkEl('sub');
      if (k === 'querySelectorAll') return () => [];
      if (k === 'matches') return () => false;
      return function () { return mkEl('r'); };
    },
    set(t, k, v) { props[k] = v; return true; },
    apply() { return mkEl('call'); }
  });
}
const els = {};
globalThis.document = {
  querySelector: s => els[s] || (els[s] = mkEl(s)),
  querySelectorAll: () => [],
  getElementById: s => els['#' + s] || (els['#' + s] = mkEl('#' + s)),
  createElement: () => mkEl('new'),
  addEventListener(){}, removeEventListener(){}, fullscreenElement:null,
  body: mkEl('body'), documentElement: mkEl('html')
};
globalThis.window = globalThis;
globalThis.navigator = {};
globalThis.location = { hash: '' };
globalThis.innerWidth = 1000; globalThis.innerHeight = 800;
globalThis.addEventListener = () => {};
globalThis.requestAnimationFrame = () => 0;
globalThis.performance = { now: () => Date.now() };
globalThis.confirm = () => true;
globalThis.URL = { createObjectURL: () => '', revokeObjectURL() {} };
globalThis.Blob = class {};

let js = fs.readFileSync(__dirname + '/flipnes.js', 'utf8');
const tail = 'refreshSlots();\n})();';
const k = js.lastIndexOf(tail);
if (k < 0) throw new Error('tail not found');
js = js.slice(0, k) + `refreshSlots();
globalThis.__T={
 load:d=>load(d), frame:()=>frame(), get fb(){return fb}, get ram(){return ram}, get vram(){return vram}, get pram(){return pram}, get oam(){return oam}, get sram(){return sram}, get chr(){return chr},
 st:()=>({A,X,Y,sp,pc,p,cyc,ctrl,mask,v,t,fx,w,oa,vbl,s0,ovf,irq,nmi,mapper,pdot}),
 setKeys:k=>{keys=k}, setKeys2:k=>{keys2=k}, setAudio:(sink,c)=>{ardr=sink;ar=1;cps=c},
 reset:()=>reset(), soft:()=>softReset(), setRegion:r=>setRegion(r), setBypass:(s,l)=>{bySpr=s;byL8=l},
 setEpsm:m=>{epMode=m;epUpd()}, setCrush:c=>{crush=c},
 cheatSet:(gg,ram)=>{chtV.fill(-1);chtC.fill(-1);chtRam=ram;chtN=0;for(const c of gg){chtV[c.a-0x8000]=c.v;chtC[c.a-0x8000]=c.c;chtN++}},
 getStateJson:()=>snapshot(), setPal:(arr)=>{for(let i=0;i<64;i++)PAL[i]=arr[i]>>>0},
 rom:()=>romId
};
})();`;
vm.runInThisContext(js, { filename: 'flipnes.js' });
const T = globalThis.__T;

const [, , romPath, nFrames, outPrefix, region, extra] = process.argv;
const rom = new Uint8Array(fs.readFileSync(romPath));
const audio = [];
T.setAudio({ push(a) { for (let i = 0; i < a.length; i++) audio.push(a[i]); }, clear() {}, setT() {}, stat() { return [0, 0]; } }, 40.58);
if (region === 'pal') T.setRegion(1);
if (extra && extra.includes('bypass')) T.setBypass(true, true);
if (extra && extra.includes('epsm1')) T.setEpsm(1);
if (extra && extra.includes('crush')) T.setCrush(true);
T.load(rom);
if (region === 'pal') T.setRegion(1);
if (extra && extra.includes('bypass')) T.setBypass(true, true);
if (extra && extra.includes('epsm1')) T.setEpsm(1);
const crc = (u8) => { let c = 0xFFFFFFFF; for (let i = 0; i < u8.length; i++) { c ^= u8[i]; for (let j = 0; j < 8; j++) c = (c >>> 1) ^ (0xEDB88320 & -(c & 1)); } return (c ^ 0xFFFFFFFF) >>> 0; };
const lines = [];
let aPos = 0;
for (let f = 0; f < +nFrames; f++) {
  // scripted pad input: pseudo random but deterministic
  const kk = ((f * 2654435761) >>> 7) & 255;
  T.setKeys(f % 5 == 4 ? 0 : kk); T.setKeys2((kk * 7 + f) & 255);
  if (extra && extra.includes('soft') && f == 20) T.soft();
  if (extra && extra.includes('hard') && f == 25) T.reset();
  if (process.env.PROG) process.stderr.write("f"+f+" ");
  T.frame();
  const s = T.st();
  const fbc = crc(new Uint8Array(T.fb.buffer.slice(0)));
  const mem = crc(new Uint8Array([...T.ram, ...T.pram, ...T.oam, ...T.vram]));
  const sr = crc(T.sram);
  const na = audio.length - aPos; aPos = audio.length;
  lines.push([f, s.A, s.X, s.Y, s.sp, s.pc, s.p, s.cyc, s.ctrl, s.mask, s.v, s.t, s.w, s.oa, s.vbl, s.s0, s.ovf, s.irq, s.nmi, fbc.toString(16), mem.toString(16), sr.toString(16), na].join(' '));
}
fs.writeFileSync(outPrefix + '.trace', lines.join('\n') + '\n');
fs.writeFileSync(outPrefix + '.audio', Buffer.from(new Float32Array(audio).buffer));
console.log('ref done', lines.length, 'frames,', audio.length, 'samples');
process.exit(0);
