/* node tests/pad_profiles_app.js PadProfiles.foil  — exercise the actual editor's Wasm ABI */
const fs = require('fs'), z = require('zlib'), assert = require('assert');
const pack = fs.readFileSync(process.argv[2]);
function piece(i) {
    const at = 32 + i*32, start = pack.readUInt32LE(at), n = pack.readUInt32LE(at+4);
    const data = pack.subarray(start, start+n);
    return n === pack.readUInt32LE(at+8) ? data : z.inflateSync(data);
}
const mod = new WebAssembly.Module(piece(1));
const font = piece(2), widths = new Map();
for (let i=0;i<font.readUInt16LE(4);i++)
    widths.set(String.fromCodePoint(font.readUInt32LE(8+i*16)),font[20+i*16]);
let mem, app, clock = 0, finger = -1, raw = 0, ops, texts, saved, connected = true, deny = false;
const str = p => mem.toString('utf8',p,mem.indexOf(0,p));
const width = s => [...s].reduce((sum,c) => { assert(widths.has(c),c); return sum+widths.get(c); },0);
let snapshot,game;
const api = {
    letters_open:()=>1, letters_height:()=>font.readUInt16LE(6), letters_width:(f,p)=>width(str(p)),
    text:(f,p,x,y,s,c)=>{ const t=str(p); width(t); texts.push(t); ops.push(['text',f,t,x,y,c]); },
    box:(...a)=>ops.push(['box',...a]), clip:(...a)=>ops.push(['clip',...a]),
    ms:()=>clock, touch:()=>finger,
    slot_info:p=>{ mem.writeInt32LE(1024,p); mem.writeInt32LE(600,p+4); return 36; },
    pad_profile:(op,p,n)=>{
        assert.equal(n,120);
        if (deny) return -3;
        const b=mem.subarray(p,p+n);
        if (op===1 || (op===0 && !connected)) return 0;
        if (op===2 && (!saved || b[0])) return 0;
        if (op===3) { saved=Buffer.from(b); saved[73]=1; return 1; }
        if(op===5) {
            if (b.readUInt32LE(76))return 0;
            if (game)game.copy(b);
            b[73]=game?1:0;
            b.fill(0,80);b.write('TEST',80);return 1;
        }
        if(op===6){game=Buffer.from(b);return 1;}
        if(op===7){game=null;return 1;}
        if(op===8){snapshot=Buffer.from(b);return 1;}
        if(op===9){if(!snapshot)return 0;snapshot.copy(b);return 1;}
        if (op===4) { saved=null; return 1; }
        b.fill(0);
        if (saved) saved.copy(b);
        else {
            b[0]=21;
            for(let i=0;i<23;i++) b[48+i]=i<15?i:255;
            b.write('Xbox Wireless Controller',80);
        }
        b.writeUInt32LE(raw,76);
        return 1;
    },
};
function draw(){ ops=[]; texts=[]; app.draw(); }
function boot(){ app=new WebAssembly.Instance(mod,{foil:api}).exports; mem=Buffer.from(app.memory.buffer); app.start(); draw(); }
function tick(bits=0){ clock+=40; raw=bits; app.update(); }
function tap(x,y){ finger=x+(y<<16); tick(); finger=-1; tick(); draw(); }
function has(s){ assert(texts.includes(s),s+' '+texts.join('/')); }
function shot(name){ if(process.argv[3])fs.writeFileSync(process.argv[3]+'/'+name+'.json',JSON.stringify(ops)); }
boot(); has('+ 새로 등록'); shot('home');
tap(100,130); has('버튼 매핑'); tap(130,105); has('이름 편집'); shot('report');
tap(569,518); tap(66,169); tap(75,243); tap(928,518); has('내 패드1');
tap(74,203); tick(3); tick(); draw(); has('한 번에 하나만 누르세요');
tick(16); tick(); draw(); has('버튼 지정 완료'); shot('guide');
tap(900,371); tick(4096); tick(12288); draw(); has('SELECT + START로 HOME을 엽니다'); tick();
tap(900,371); tick(12288); draw(); has('SELECT + START로 HOME을 엽니다'); tick();
tick(4096); finger=900+(371<<16); tick(4096); finger=-1; tick(12288); draw();
has('SELECT + START로 HOME을 엽니다'); has('SELECT + START'); tick();
tap(674,105); has('스틱 데드존 30%');
tap(674,105); has('스틱 데드존 60%');
tap(830,536); assert.equal(saved[74],60); assert.equal(saved[48+4],5); assert.equal(saved[48+5],4);
assert.equal(saved[48+12],12); assert.equal(saved[48+13],13); assert.equal(saved[48+14],14);
boot(); has('내 패드1');
tap(331,289); tap(740,35); assert.equal(snapshot[74],60);
tap(410,30);has('TEST');tap(674,105);has('스틱 데드존 75%');
tap(830,536);assert.equal(game[74],75);assert.equal(saved[74],60);
tap(331,289);tap(410,30);has('스틱 데드존 75%');tap(890,35);has('스틱 데드존 60%');
tap(632,542);tap(642,359);assert(!game && saved);
console.log('PASS editor game scope, backup preview and game-only deletion');
connected=false; boot(); has('내 패드1');
tap(331,289); tap(632,542); tap(287,366); assert(saved); tap(631,535); tap(642,359);
assert(!saved); deny=true; boot(); has('SD의 앱과 인증 파일을 함께 설치하세요');
console.log('PASS: actual Wasm, new pad, name, multi-key rejection, swap, restart, offline delete/cancel, permission denial. Linear bytes:',mem.length);
