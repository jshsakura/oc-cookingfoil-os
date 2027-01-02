const fs=require('fs'),z=require('zlib'),assert=require('assert');
const pack=fs.readFileSync(process.argv[2]);
const pos=pack.readUInt32LE(64),len=pack.readUInt32LE(68);
let mem,t=-1,p=0,count=15,loaded=[],texts=[],tiles=[];
let remote=-4,password=0,logins=0;
let clock=0,zoomed,protocol;
const urls={dav_url2:'https://second/book/',dav_url3:'https://third/book/',dav_url:'https://nas/photos/',smb_folder:'smb://nas/Share/Album',ftp_folder:'ftp://nas:21/photos/'};
const stringAt=q=>mem.toString('utf8',q,mem.indexOf(0,q));
let netbook=false,syncResult=0;
let slotIndex=0,predictions=[],pinned=false,forgot=-1;
let inArchive=0,saved=0,scroll=0;
let album=false,depth=0,star=false,resume=false,filtered=false;
const api={
    gallery_name:(i,d,n)=>{assert(n<=100);mem.write('Trips\0',d);return 5;},
    ms:()=>clock,
    config_get:(key,out)=>{const url=urls[stringAt(key)];assert(url);mem.write(url+'\0',out);return url.length;},
    dav_login:(url,user)=>{assert.equal(stringAt(url),[urls.dav_url,urls.smb_folder,urls.ftp_folder][logins]);assert.equal(stringAt(user),'1');assert.equal(password,2);logins++;return 0;},
    gallery:(op,i,x,y)=>{
        if(op===32||op===34)return -1;
        if(op===28)return -1;
        if(op===29){slotIndex=i;return 0;}
        if(op===26)return +pinned;
        if(op===27){forgot=i;return 0;}
        if(op===22){syncResult=-4;return -4;}
        if(op===23)return i?-6:syncResult;
        if(op===24)return 256;
        if(op===25){predictions.push(i);return 1;}
        if(netbook && op===9 && i===1)return 3;
        if(netbook && op===10){remote=-4;return -4;}
        if(op===30)return 0;
        if(op===16){assert.equal(i,21);return 1;}
        if(op===20)return inArchive;
        if(op===17)return i<0?saved:(saved=i,0);
        if(op===19)return scroll=Math.max(0,Math.min(480,scroll+i));
        if(op===9)return album&&!depth&&!filtered&&i===1?1:star?2:0;
        if(op===10){depth=i>=0?1:0;return depth&&!inArchive?1:2;}
        if(op===11){filtered=i;return i?+star:depth?1:2;}
        if(op===12 && album && !depth && i===1){pinned=!pinned;return 1;}
        if(op===12){star=!star;return +star*2;}
        if(op===13){resume=album;return 0;}
        if(op===14)return resume?(depth?0:1):-1;
        if(op===15)return depth;
        if(op===8||op===31){zoomed=[i,x,y];return 1;}if(op===0){depth=0;filtered=false;return count;}if(op===5){protocol=i;return -4;}if(op===6)return remote;if(op===7)return password=i===0?0:password+(i===-1?-1:1);if(op===3)return loaded.at(-1)?.[0]===1?4095:1;if(op===4){tiles.push(i);return 1;} loaded.push([op,i]);return 0;},
    letters_open:()=>1,letters_height:()=>19,letters_width:()=>80,
    slot_info:q=>{mem.writeInt32LE(1024,q);mem.writeInt32LE(600,q+4);return 36;},
    box(){},frame(){},text:(f,s)=>texts.push(mem.toString('utf8',s,mem.indexOf(0,s))),
    touch:()=>t,pad:()=>p
};
const app=new WebAssembly.Instance(new WebAssembly.Module(z.inflateSync(pack.subarray(pos,pos+len))),{foil:api}).exports;
mem=Buffer.from(app.memory.buffer);
function step(){app.update();app.draw();}
function swipe(x,y,end=x){t=x+(y<<16);step();t=end+(y<<16);step();t=-1;step();}
function key(n){p=n;step();p=0;step();}
app.start();step();assert.equal(tiles.length,12);
swipe(130,120);assert.deepEqual(loaded.at(-1),[2,0]);
swipe(780,350,120);assert.deepEqual(loaded.at(-1),[2,1]);
key(32);assert.deepEqual(loaded.at(-1),[1,0]);
swipe(890,557);assert.deepEqual(loaded.at(-1),[1,12]);
key(16);assert.deepEqual(loaded.at(-1),[2,13]);
key(8);key(8);assert.deepEqual(loaded.at(-1),[2,14]);
swipe(512,250);swipe(100,560);assert.deepEqual(loaded.at(-1),[1,12]);
count=0;swipe(956,36);assert(texts.includes('사진이 없습니다'));
count=-3;key(16);assert(texts.includes('앱 인증 파일을 확인하세요'));
swipe(630,38);assert(texts.includes('NAS 사진 목록을 불러오는 중'));
remote=-7;step();assert(texts.includes('로그인 실패  /  계정과 읽기 권한을 확인하세요'));
remote=13;key(16);step();assert.deepEqual(loaded.at(-1),[1,0]);assert(texts.includes('1  /  13'));
key(16);assert.deepEqual(loaded.at(-1),[2,0]);key(32);
count=2;swipe(430,38);assert(texts.includes('1  /  2'));
swipe(712,36);assert(texts.includes('WebDAV'));
swipe(490,552);assert(texts.includes(urls.dav_url2));
swipe(688,552);assert(texts.includes(urls.dav_url3));
swipe(300,552);assert(texts.includes(urls.dav_url));
swipe(360,146);swipe(62,251);swipe(300,188);swipe(62,251);swipe(144,251);
assert(texts.includes('**'));assert(!texts.includes('12'));
swipe(900,560);step();assert.equal(logins,1);assert.equal(texts.at(-1),'1  /  13');
for (const mode of [1,2]) {
    swipe(712,36);swipe(162+mode*160,32);
    swipe(360,146);swipe(62,251);swipe(300,188);swipe(62,251);swipe(144,251);
    swipe(900,560);
    if(mode===2){ assert.equal(logins,2);assert(texts.includes('평문 전송 동의'));swipe(900,560); }
    step();assert.equal(slotIndex,mode);assert.equal(protocol,mode);assert.equal(logins,mode+1);
}
key(16);key(1);assert.deepEqual(zoomed,[2,512,300]);
swipe(700,250,300);assert.deepEqual(zoomed,[2,912,300]);
key(1);assert.equal(zoomed[0],3);key(32);
swipe(500,220);swipe(892,556);clock=4999;step();assert.deepEqual(loaded.at(-1),[2,0]);
clock=5001;step();assert.deepEqual(loaded.at(-1),[2,1]);key(32);
console.log("PASS Wasm SD/DAV/SMB/FTP, auth, plaintext warning, swipe, pan, zoom, timer and gamepad");

swipe(712,36);swipe(900,34);assert.equal(forgot,-1);
swipe(900,34);assert.equal(forgot,2);
album=true;swipe(400,36);swipe(480,111);assert(pinned && !depth);
swipe(480,111);assert(!pinned);assert(texts.includes('Trips'));
swipe(360,120);assert.equal(depth,1);
key(16);swipe(512,240);swipe(510,562);assert(star);key(32);
swipe(310,560);assert(filtered);key(16);swipe(512,240);swipe(510,562);key(32);
assert(!star && texts.includes('이 폴더에 즐겨찾기가 없습니다'));
swipe(310,560);key(32);assert.equal(depth,0);
swipe(400,36);assert.equal(depth,1);assert.deepEqual(loaded.at(-1),[1,0]);
console.log("PASS folder, favorite, removal, empty filter, resume");

swipe(510,555);swipe(530,184);swipe(400,270);swipe(810,345);swipe(650,433);assert(texts.includes('앨범 지정됨'));
album=false;resume=false;count=12;swipe(340,34);assert.equal(predictions.length,0);
swipe(690,555);assert.deepEqual(loaded.at(-1),[18,0]);
key(2);assert.equal(scroll,480);
swipe(500,552);key(4);assert.deepEqual(loaded.at(-1),[18,1]);assert.equal(saved,1);assert.deepEqual(predictions,[1,2]);
key(32);swipe(690,555);assert.deepEqual(loaded.at(-1),[18,1]);
swipe(320,557);assert.deepEqual(loaded.at(-1),[2,1]);
assert(predictions.length && predictions.every(i=>i>=0 && i<count));
console.log("PASS standby selection, comic scroll, RTL, per-book resume and fit");

swipe(635,485);assert.equal(zoomed[0],2);swipe(390,485);swipe(512,485);
swipe(690,36);assert.deepEqual(loaded.at(-1),[21,1]);
swipe(860,36);assert.deepEqual(loaded.at(-1),[18,1]);

assert(predictions.length && predictions.every(i=>i>=0 && i<count));
console.log("PASS standby options, portrait rotation, continuous mode toggle");
scroll=480;key(2);assert.deepEqual(loaded.at(-1),[18,2]);
scroll=0;key(1);assert.deepEqual(loaded.at(-1),[18,1]);assert.equal(scroll,480);
console.log("PASS scroll transitions across page boundaries in both directions");

key(32);album=true;resume=false;count=2;swipe(340,34);
inArchive=1;saved=0;swipe(365,110);assert.deepEqual(loaded.at(-1),[2,0]);
console.log("PASS directly opening an archive from the shelf");
const beforeSeek=loaded.length;
t=288+(49<<16);step();t=92+(52<<16);step();assert.equal(loaded.length,beforeSeek);
t=92+(175<<16);step();t=-1;step();assert.equal(loaded.length,beforeSeek);
swipe(316,52,92);assert.equal(saved,1);
swipe(512,230);swipe(288,52,540);assert.equal(saved,0);
console.log("PASS seek preview, drag cancellation, RTL first and last pages");

key(32);album=false;resume=false;depth=0;inArchive=0;netbook=true;remote=2;
swipe(550,34);step();
swipe(510,551);swipe(645,427);assert(texts.includes('NAS 사진을 SD 카드로 복사 중'));
syncResult=2;step();assert(texts.includes('2장 저장 완료'));key(32);
swipe(510,551);swipe(645,427);key(32);assert(texts.includes('기존 대기 앨범을 유지합니다'));key(32);
swipe(364,124);assert(texts.includes('NAS 압축책 열기'));key(32);assert.equal(remote,2);
swipe(364,124);swipe(655,421);assert.equal(remote,-4);step();assert(texts.includes('256 KB'));
netbook=false;inArchive=1;remote=3;saved=2;step();assert.deepEqual(loaded.at(-1),[2,2]);
console.log("PASS remote archive prompt, progress, open, album copy and cancellation");
