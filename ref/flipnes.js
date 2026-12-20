
(()=>{
const $=s=>document.querySelector(s),msg=t=>$('#m').textContent=t;
const cx=$('#s').getContext('2d',{alpha:false,desynchronized:true}),img=cx.createImageData(256,240),fb=new Uint32Array(img.data.buffer);
const PAL="666666,002A88,1412A7,3B00A4,5C007E,6E0040,6C0600,561D00,333500,0B4800,005200,004F08,00404D,000000,000000,000000,ADADAD,155FD9,4240FF,7527FE,A01ACC,B71E7B,B53120,994E00,6B6D00,388700,0D9300,008F32,007C8D,000000,000000,000000,FFFEFF,64B0FF,9290FF,C676FF,F36AFF,FE6ECC,FE8170,EA9E22,BCBE00,88D800,5CE430,45E082,48CDDE,4F4F4F,000000,000000,FFFEFF,C0DFFF,D3D2FF,E8C8FF,FBC2FF,FEC4EA,FECCC5,F7D8A5,E4E594,CFEF96,BDF4AB,B3F3CC,B5EBF2,B8B8B8,000000,000000".split(',').map(h=>{const n=parseInt(h,16);return 0xFF000000|(n&255)<<16|(n>>8&255)<<8|n>>16});
let ram=new Uint8Array(2048),sram=new Uint8Array(8192),vram=new Uint8Array(2048),pram=new Uint8Array(32),oam=new Uint8Array(256);
let byL8=false,bySpr=false;   /* "bypass screen limits" switches, set by the Bypass panel */
const pxi=new Uint16Array(256*240);   /* palette index (0-63) of every pixel on screen, plus the colour emphasis bits in bits 6-8, so a palette change can repaint a paused picture */
/* PPUMASK colour effects. Bit 0 = greyscale (palette index ANDed with $30). Bits 5-7 = colour emphasis (red, green, blue): each emphasised
   channel leaves itself alone and dims the other two. Games use these for flashes and tints (SMB3's warp whistle flash, for example). */
function emph(c,e){let r=c&255,g=c>>8&255,b=c>>16&255;
 if(e&1){g*=.75;b*=.75}if(e&2){r*=.75;b*=.75}if(e&4){r*=.75;g*=.75}
 return(0xFF000000|(b|0)<<16|(g|0)<<8|(r|0))>>>0}
const pcol=v=>v>>6?emph(PAL[v&63],v>>6):PAL[v&63];
let romBytes,romPrgOff=0,romChrOff=0,romName='game.nes';
let prg,chr,chrRam,mapper=0,vert=0,prgB=0,chrB=0;
let A,X,Y,sp,pc,p,nmi,cr,dmy=0,stall=0,bus=0,ibus=0,x5=0,pb=0,hasRam=1;   /* ibus: the CPU's internal data bus, only what the CPU itself last read or wrote (DMA fetches don't touch it); a CPU read of $4015 takes bit 5 from it. x5: set while a DMA read of the APU registers is in flight, whose bit 5 comes from the external bus instead */
const pa=new Uint8Array(8);
function pset(v,m){pb=pb&~m|v&m;for(let i=0;i<8;i++)if(m>>i&1)pa[i]=0}
let ctrl,mask,vbl,s0,ovf,v,t,fx,w,oa,buf,keys=0,latch=0,strobe=0,hit=-1,debt=0;
let running=false,paused=false;
let mmcAt=-1;
let R=[0,2,4,5,6,7,0,1],bsel=0,mlat=0,mcnt=0,mrel=0,men=0,irq=0;
const bg=new Uint8Array(256),sv=new Uint8Array(256),sb=new Uint8Array(256);
/* Cheats. Game Genie codes (and hex codes aimed at $8000-$FFFF) patch the value the CPU reads: chtV holds the replacement (or -1),
   chtC the compare value (or -1 for none). Hex codes aimed at RAM are written once a frame by chtPoke. */
let chtN=0,chtRam=[];const chtV=new Int16Array(32768).fill(-1),chtC=new Int16Array(32768).fill(-1);
function chtPoke(){for(const c of chtRam){const a=c.a,ar=a<0x2000?ram:sram,i=a<0x2000?a&0x7ff:a-0x6000;if(c.c>=0&&ar[i]!=c.c)continue;ar[i]=c.v}}
let cpro=0,sub63=0,m63l=0,m63n=0,m63ob=0,m63log=[];const m63p=new Int32Array(4);

/* ---- CPU bus cycles ----
   While an instruction runs (inS), every bus access is one CPU cycle: the APU is clocked right before the access (bt), so the DMC
   timer, its sample buffer and the DMC DMA are in the right state for each individual cycle of the instruction. A DMC DMA request is
   served on the next CPU *read* cycle: the CPU is halted for 3 or 4 cycles (halt, dummy, [alignment], get), the DMC reads its byte,
   and the halted read is then repeated. rd1/wr1 are the raw accesses with no cycle accounting (used by the DMC and OAM DMA). */
let inS=false,tkd=0,dmaCy=0,dmaN=0,dmcReq=0,dmcDly=0,cyc=0,tHi=0,inOam=0,dmaOn=0;
function bt(r,a){atick();tkd++;if(r&&dmcReq)dmcDma(a)}
function rd(a){if(inS)bt(1,a);return ibus=rd1(a)}
function wr(a,d){if(inS)bt(0);ibus=d;wr1(a,d)}
/* Implicit DMA abort. When the DMA of a 1-byte, non-looping sample finishes on the last APU cycle before the bit counter resets,
   the byte goes straight into the shift register and the sample is restarted, so the reload DMA that follows is requested and
   then cancelled a few cycles later: the CPU loses a single cycle (or nothing, if the cancel lands before the halt cycle). */
let impK=3;
function dmcImplicit(){if(D.len==1&&!D.loop&&D.bits==1&&D.tm==0&&D.buf>=0){D.shift=D.buf;D.sil=0;D.ca=D.addr;D.cl=D.len;D.disAt=cyc+impK}}
function dmcGet(){D.buf=rd1(D.ca);D.ca=(D.ca+1)&0xffff|0x8000;D.cl--;if(!D.cl){if(D.loop){D.ca=D.addr;D.cl=D.len}else if(D.ie)D.irq=1}dmaN++}
function oamDmaRun(){
 let sc=0,oh=1,oOn=1,dRun=0,dH=0,dD=0;dmaOn=1;
 while(oOn||dRun){
  atick();tkd++;
  if(dmcReq){dmcReq=0;if(D.buf<0&&D.cl>0&&!dRun){dRun=1;dH=1;dD=1}}
  if(oh)oh=0;                                                                  /* halt cycle */
  else if(cyc&1){if(dRun&&!dH&&!dD){dmcGet();dRun=0;dmcImplicit()}else if(oOn&&!(sc&1))sc++}  /* get cycle: DMC read, or OAM read, or realignment */
  else if(oOn&&(sc&1)){sc++;if(sc==512)oOn=0}                                   /* put cycle: OAM write */
  if(dH)dH=0;else if(dD)dD=0}
 dmaOn=0;if(D.dsb){D.cl=0;D.dsb=0}}
function dmcFetch(a){const v=rd1(D.ca);if(a>=0x4000&&a<0x4020){const lo=D.ca&31;if(lo>=0x15&&lo<=0x17){bus=v;x5=1;rd1(0x4000|lo);x5=0}}return v}
function dmcDma(a=-1){dmcReq=0;if(D.buf>=0||D.cl<=0)return;
 if(D.disAt&&cyc>=D.disAt-(2)){atick();tkd++;dmaCy++;D.disAt=0;D.dsb=0;D.cl=0;return}   /* explicit abort: only the halt cycle is lost */
 dmaOn=1;
 const n=inOam?2:(cyc&1)?3:4,hr=!inOam&&(a>=0x2000&&a<0x4000||a==0x4015),pad=!inOam&&(a==0x4016||a==0x4017);
 if(hr||pad)rd1(a);   /* the halt cycle's read */
 for(let i=1;i<n;i++){atick();tkd++;if(hr&&i<n-1)rd1(a)}   /* dummy and alignment cycles; the last cycle is the DMC's own read */
 const fv=dmcFetch(a);D.ca=(D.ca+1)&0xffff|0x8000;D.cl--;if(!D.cl){if(D.loop){D.ca=D.addr;D.cl=D.len}else if(D.ie)D.irq=1}
 atick();tkd++;dmaCy+=n;dmaN++;dmcReq=0;D.buf=fv;dmaOn=0;   /* the byte reaches the sample buffer after this cycle's APU tick, so a bit-counter reset on this very cycle still finds the buffer empty */
 if(D.dsb){D.cl=0;D.dsb=0}else dmcImplicit()}
function rd1(a){let v=rd0(a);if(chtN&&a>=0x8000){const i=a-0x8000,c=chtV[i];if(c>=0&&(chtC[i]<0||chtC[i]==v))v=c}if(a!=0x4015)bus=v;return v}
function rd0(a){
 if(a<0x2000)return ram[a&0x7ff];
 if(mapper==20&&a>=0x4020)return fdsRd(a);
 if(mapper==5&&a>=0x5000)return m5Rd(a);
 if(a>=0x8000&&mapper==63){const o=m63p[a>>13&3];if(o<0){m63ob++;return bus}return prg[o+(a&0x1fff)]}
 if(a>=0x8000&&mapper==90)return prg[jyP[a>>13&3]+(a&0x1fff)];
 if(a>=0x8000)return prg[mapper==4?mmcPrg(a):mapper==1?m1prg(a):mapper==2?(a<0xC000?prgB*16384+(a&0x3fff):prg.length-16384+(a&0x3fff)):(a&0x7fff)%prg.length];
 if(a<0x4000)return ppuR(a&7);
 if(a==0x4016){if(strobe)latch=inp();const b=latch&1;if(!strobe)latch=latch>>1|128;return(bus&0xe0)|b}
 if(a==0x4015){const v=(P[0].len>0)|(P[1].len>0)<<1|(T.len>0)<<2|(N.len>0)<<3|(D.cl>0)<<4|(x5?bus:ibus)&32|(fIrq?64:0)|(D.irq?128:0);if(fIrq){fAck=1;fClr=1}return v}   /* a read acknowledges the flag only after that cycle's interrupt poll, so the poll still sees it (fAck) */
 if(mapper==90&&a>=0x5000&&a<0x8000){const r=jyLow(a);if(r>=0)return r}
 if(a>=0x6000&&hasRam)return sram[a-0x6000];
 if(a==0x4017){if(strobe)latch2=inp2();const b=latch2&1;if(!strobe)latch2=latch2>>1|128;return(bus&0xe0)|b}   /* pad 2: live keys or gamepad, or the movie's player 2 during playback */
 return a==0x4017?bus&0xe0:bus}
let lastD4014=-9,SK4=2,secSkip=0,busV=0,K7=6,bLo=0,bHi=0,BD=0,vPre=0;
function wr1(a,d){bus=d;if(a==0x4014||a>=0x4020)ppuSync();if(jyWr)jyClk();
 if(a<0x2000)ram[a&0x7ff]=d;
 else if(a<0x4000)ppuW(a&7,d);
 else if(a==0x4014){const rm2=cyc-lastD4014<=1;lastD4014=cyc;const b=d<<8,act=pc>=0x4000&&pc<0x4020;for(let i=0;i<256;i++){const sa=b+i,lo=sa&31;let v;if(act&&lo>=0x15&&lo<=0x17){bus=(sa>=0x4000&&sa<0x4020)?bus:rd1(sa);x5=1;v=rd1(0x4000|lo);x5=0}else v=(sa>=0x4000&&sa<0x4020)?bus:rd1(sa);oam[(oa+i)&255]=v;bus=v;if(fClr){fClr=0;fIrq=0}}pset(bus,255);if(!rm2)stall++}   /* each DMA byte takes 2 CPU cycles, so a $4015 read's pending flag clear has landed before the next byte */
 else if(a==0x4016){if(d&1){if(!strobe)tHi=cyc;strobe=1}else{if(strobe&&(cyc-tHi>1||!(cyc&1))){latch=inp();latch2=inp2()}strobe=0}if(epOn)epUni(d)}
 else if(a<0x4018)apuW(a,d)
 else if(a>=0x401c&&a<0x4020){if(epMode!=2){if(!epOn){epSeen=1;epUpd();msg('EPSM audio detected (write to $'+a.toString(16).toUpperCase()+')')}epPort(a&3,d)}}   /* EPSM, mapper-specific access */
 else if(mapper==5&&a>=0x5000)m5Wr(a,d)
 else if(mapper==20)fdsWr(a,d)
 else if(a>=0x5000&&a<0x6000){if(mapper==90)jyW5(a,d)}
 else if(a>=0x8000){if(mapper==90)jyW(a,d);else if(mapper==4)mmcW(a,d);else if(mapper==1)m1w(a,d);else if(mapper==2)prgB=d%(prg.length>>14);else if(mapper==3)chrB=d%(chr.length>>13);else if(mapper==63)m63w(a)}
 else if(a>=0x6000&&hasRam)sram[a-0x6000]=d}

/* Mapper 1 (MMC1). Five serial writes to $8000-$FFFF fill a shift register (bit 0 of each write, lowest bit first); the fifth write
   copies it into the register chosen by address bits 14-13: control, CHR 0, CHR 1 or PRG. A write with bit 7 set clears the shift register
   and sets PRG mode 3. A read-modify-write instruction writes twice back to back, and the chip ignores the second write.
   Control: bits 0-1 mirroring (0/1 one screen low/high, 2 vertical, 3 horizontal), bits 2-3 PRG mode, bit 4 CHR mode (0: one 8 KiB bank, 1: two 4 KiB banks).
   Boards with 512 KiB of PRG (SUROM) use bit 4 of CHR 0 to pick which 256 KiB half is visible. PRG RAM is always enabled and not banked. */
let m1s=0,m1c=0,m1ctl=0x0c,m1c0=0,m1c1=0,m1p=0,m1ls=-1,one=-1;
function m1map(){const m=m1ctl&3;one=m<2?m:-1;vert=m==2?1:0}
function m1reset(){m1s=m1c=0;m1ctl=0x0c;m1c0=m1c1=m1p=0;m1ls=-1;m1map()}
function m1w(a,d){if(stepN==m1ls)return;m1ls=stepN;
 if(d&128){m1s=m1c=0;m1ctl|=0x0c;m1map();return}
 m1s|=(d&1)<<m1c;
 if(++m1c==5){const v=m1s;m1s=m1c=0;switch(a>>13&3){case 0:m1ctl=v;m1map();break;case 1:m1c0=v;break;case 2:m1c1=v;break;default:m1p=v&15}}}
function m1prg(a){const n=prg.length>>14,big=n>16,o=big?(m1c0>>4&1)<<4:0,last=big?o+15:n-1,md=m1ctl>>2&3;let b;
 if(md<2)b=o+(m1p&14)+(a>>14&1);
 else if(md==2)b=a<0xc000?o:o+m1p;
 else b=a<0xc000?o+m1p:last;
 return(b%n)*16384+(a&0x3fff)}
function m1chr(a){const n=Math.max(1,chr.length>>12);let b;
 if(m1ctl&16)b=a<0x1000?m1c0:m1c1;else b=(m1c0&0x1e)|(a>>12&1);
 return(b%n)*4096+(a&0xfff)}
const mmcPrg=a=>{const n=prg.length>>13,s=a>>13&3,m=bsel&0x40;const b=s==1?R[7]:s==3?n-1:(s==0)==!m?R[6]:n-2;return(b%n)*8192+(a&0x1fff)};
const mmcChr=a=>{const s=(a>>10)^((bsel>>7&1)<<2),b=s<4?(R[s>>1]&254)|(s&1):R[s-2];return(b%(chr.length>>10))*1024+(a&0x3ff)};
function mmcW(a,d){switch(a&0xe001){case 0x8000:bsel=d;break;case 0x8001:R[bsel&7]=d;break;case 0xa000:vert=d&1?0:1;break;case 0xc000:mlat=d;break;case 0xc001:mcnt=0;mrel=1;break;case 0xe000:men=0;irq=0;break;case 0xe001:men=1}}
function mmcClk(){if(mcnt==0||mrel){mcnt=mlat;mrel=0}else mcnt--;if(mcnt==0&&men)irq=1}
/* Mapper 63 (NTDEC multicart). The ADDRESS of any write to $8000-$FFFF is the register; the data is ignored.
   Submapper 0 is modelled on MesenCE's Bmc63, because dumps get tested against it:
   A0 mirroring (0 vertical, 1 horizontal), A1 mode (0 = NROM-128, 1 = NROM-256), A2 picks the 16 KiB half of a 32 KiB block,
   A3-A9 pick the 32 KiB block, A9+A8 both set makes $8000-$BFFF open bus, and A11 makes $E000-$FFFF (the vectors)
   come from block A2-A6 instead. Banks past the end of the ROM wrap around.
   A10 is the CHR-RAM protect bit on the real board. It is tracked but NOT enforced, like Mesen, so a ROM that
   sets it before its CHR data is copied in still gets its graphics.
   Submapper 1 (82AB board) follows the NESdev wiki: 7-bit bank, protect bit at A9, missing banks read open bus. */
function m63map(a){
 const np=(prg.length>>13)||1,pg=q=>q%np*8192,s2=a&2,b1=a>>1&2,base=a>>1&0x1fc;
 if(sub63){const n=a>>2&127,t=prg.length>>14,bk=b=>b<t?b*16384:-1,lo=bk(s2?n&254:n),hi=bk(s2?n|1:n);
  m63p[0]=lo;m63p[1]=lo<0?-1:lo+8192;m63p[2]=hi;m63p[3]=hi<0?-1:hi+8192;return}
 const ob=(a&0x300)==0x300;
 m63p[0]=ob?-1:pg(base|(s2?0:b1));
 m63p[1]=ob?-1:pg(base|(s2?1:b1|1));
 m63p[2]=pg(base|(s2?2:b1));
 m63p[3]=pg(a&0x800?(a&0x7c)|((a&6)?3:1):base|(s2?3:b1|1))}
function m63w(a){
 m63l=a;m63n++;m63log.push(a.toString(16).toUpperCase().padStart(4,'0')+' @ '+(pc|0).toString(16).toUpperCase().padStart(4,'0'));
 if(m63log.length>8)m63log.shift();
 cpro=a>>(sub63?9:10)&1;vert=(a&1)^1;m63map(a)}
/* Mapper 90 (J.Y. Company ASIC, also sold as the "Super Mario World" style fan ports). Written from the NESdev description
   and checked against how Mesen splits the chip up:
   PRG  $8000-$8003 hold four 7-bit bank registers; $D000 bits 0-1 pick 32/16/8 KiB banking (mode 3 reverses the bit order of
        the bank numbers), bit 2 chooses between "last bank fixed" and "register 3 at the end", bit 7 maps register 3 at $6000.
   CHR  $9000-$97FF low and $A000-$A7FF high bytes of eight 1 KiB bank registers; $D000 bits 3-4 pick 8/4/2/1 KiB banking.
        $D003 bit 5 clear = "block mode": registers are masked to the mode's size and the block bits from $D003 are added.
   NT   $D001 picks vertical / horizontal / one-screen. ($B000-$B007 and $D000 bit 5 only do something on mappers 209/211, so
        mapper 90 ignores them; honouring them scrambled the overworld map in the Super Mario World port.)
   IRQ  $C000-$C007: a prescaler and an 8-bit counter, counting CPU cycles, PPU A12 rises (counted raw, with no filter: 34 per line while the background uses $1000, plus 8 if the sprites do),
        PPU reads (approximated as 170 per line) or CPU writes, up or down. The "funky" mode bit is not modelled.
   $5800/$5801 are the hardware multiplier. */
const jyNew=()=>({prg:[0,0,0,0],cl:[0,0,0,0,0,0,0,0],ch:[0,0,0,0,0,0,0,0],nl:[0,0,0,0],nh:[0,0,0,0],mode:0,d001:0,d002:0,d003:0,src:0,dir:0,small:0,en:0,pre:0,cnt:0,xor:0,m1:0,m2:0,test:0});
let jy=jyNew(),jyCpu=false,jyWr=false,jy6=-1;const jyP=new Int32Array(4),jyC=new Int32Array(8),jyN=new Int32Array(4);
function jyUpd(){
 const J=jy,np=(prg.length>>13)||1,pg=q=>((q%np)+np)%np*8192,md=J.mode&3,fx=!(J.mode&4),
  rv=b=>md==3?(b&1)<<6|(b&2)<<4|(b&4)<<2|b&8|(b&16)>>2|(b&32)>>4|(b&64)>>6:b,r=J.prg.map(rv);
 let p0,p1,p2,p3;
 if(md==0){const b=fx?np-4:r[3]<<2;p0=b;p1=b+1;p2=b+2;p3=b+3}
 else if(md==1){const a=r[1]<<1,b=fx?np-2:r[3]<<1;p0=a;p1=a+1;p2=b;p3=b+1}
 else{p0=r[0];p1=r[1];p2=r[2];p3=fx?np-1:r[3]}
 jyP[0]=pg(p0);jyP[1]=pg(p1);jyP[2]=pg(p2);jyP[3]=pg(p3);
 jy6=J.mode&0x80?pg(md==0?r[3]<<2|3:md==1?r[3]<<1|1:r[3]):-1;
 const cm=J.mode>>3&3,blockMode=!(J.d003&0x20),blk=(J.d003&0x18)>>2|J.d003&1,nc=(chr.length>>10)||1,sh=5+cm,mk=(1<<sh)-1,
  rg=i=>blockMode?(J.cl[i]&mk)|blk<<sh:J.cl[i]|J.ch[i]<<8,cp=(i,q)=>{jyC[i]=((q%nc)+nc)%nc*1024},mc=J.d003&0x80;
 if(cm==0)for(let i=0;i<8;i++)cp(i,rg(0)<<3|i);
 else if(cm==1)for(let i=0;i<4;i++){cp(i,rg(0)<<2|i);cp(4+i,rg(mc?0:4)<<2|i)}
 else if(cm==2){const s=[0,2,mc?0:4,mc?2:6];for(let k=0;k<4;k++)for(let i=0;i<2;i++)cp(k*2+i,rg(s[k])<<1|i)}
 else for(let i=0;i<8;i++)cp(i,rg(i));
 const m=J.d001&3;   /* nametables: plain mirroring only. The per-nametable registers and CHR-ROM nametables exist only on mappers 209/211 */
 for(let i=0;i<4;i++)jyN[i]=-((m==0?i&1:m==1?i>>1:m-2)+1)
 const cnt=J.dir==1||J.dir==2;jyCpu=cnt&&J.src==0;jyWr=cnt&&J.src==3}
const jyNtRd=a=>{const o=jyN[a>>10&3];return o<0?vram[((-o-1)<<10)|(a&0x3ff)]:chr[o+(a&0x3ff)]};
const jyNtWr=(a,d)=>{const o=jyN[a>>10&3];if(o<0)vram[((-o-1)<<10)|(a&0x3ff)]=d;else if(chrRam)chr[o+(a&0x3ff)]=d};
const jyTrig=()=>{if(jy.en)irq=1};
function jyClk(){const J=jy;if(J.dir!=1&&J.dir!=2)return;
 const mk=J.small?7:255;let q=J.pre&mk,fire=false;
 if(J.dir==1){q=q+1&mk;fire=q==0}else if(q==0){q=mk;fire=true}else q--;
 J.pre=J.pre&~mk|q;
 if(fire){if(J.dir==1){J.cnt=J.cnt+1&255;if(J.cnt==0)jyTrig()}else{J.cnt=J.cnt-1&255;if(J.cnt==255)jyTrig()}}}
const jyClkN=n=>{while(n-->0)jyClk()};
function jyW(a,d){const J=jy,i=a&7;
 switch(a&0xf000){
  case 0x8000:J.prg[i&3]=d&0x7f;break;
  case 0x9000:J.cl[i]=d;break;
  case 0xa000:J.ch[i]=d;break;
  case 0xb000:(i<4?J.nl:J.nh)[i&3]=d;break;
  case 0xc000:switch(i){
   case 0:if(d&1)J.en=1;else{J.en=0;irq=0}break;
   case 1:J.dir=d>>6&3;J.small=d>>2&1;J.src=d&3;break;
   case 2:J.en=0;irq=0;break;
   case 3:J.en=1;break;
   case 4:J.pre=d^J.xor;break;
   case 5:J.cnt=d^J.xor;break;
   case 6:J.xor=d}break;
  case 0xd000:if(i==0)J.mode=d;else if(i==1)J.d001=d;else if(i==2)J.d002=d;else if(i==3)J.d003=d}
 jyUpd()}
function jyW5(a,d){if(a==0x5800)jy.m1=d;else if(a==0x5801)jy.m2=d;else if(a==0x5803)jy.test=d}
function jyLow(a){   /* $5000-$7FFF reads; -1 means "nothing here, use the normal path" */
 if(a<0x6000){switch(a){case 0x5000:return 0;case 0x5800:return jy.m1*jy.m2&255;case 0x5801:return jy.m1*jy.m2>>8&255;case 0x5803:return jy.test}return -1}
 return jy6>=0?prg[jy6+(a&0x1fff)]:-1}
function jyReset(){jy=jyNew();jyUpd();irq=0}
/* ---- Mapper 5 (MMC5) ----
   PRG   $5100 picks 32/16/16+8/8 KB banking. $5113 is the RAM bank at $6000, $5114-$5117 the banks at $8000-$FFFF; bit 7 of $5114-$5116 chooses ROM (1) or RAM (0),
         $5117 is always ROM and holds the last bank at power-on. RAM (up to 64 KB, in 8 KB banks) takes writes only after $5102=2 and $5103=1.
   CHR   $5101 picks 8/4/2/1 KB banking. $5120-$5127 are register set A, $5128-$512B set B; $5130 supplies two upper bits for the registers written afterwards.
         With 8x16 sprites the sprites read set A and the background set B; with 8x8 sprites (and for $2007 accesses) the set written last is used.
   NT    $5105 gives each of the four nametables a source: CIRAM page 0 or 1, ExRAM, or fill mode ($5106 tile, $5107 colour).
   ExRAM $5104: 0 and 1 use it as a nametable (written only while rendering), 1 also as extended attributes (per-tile 4 KB CHR bank and palette), 2 as plain RAM, 3 read-only.
   Split $5200-$5202: a vertical band of the background (left or right of a tile column) is drawn from ExRAM with its own Y scroll and CHR bank.
   IRQ   $5203 compare, $5204 enable (write) / pending and in-frame flags (read). The real chip finds scanlines by watching three equal nametable fetches; here the
         scanline counter is stepped once per rendered line, the counter restarting when rendering has been off.
   Math  $5205 x $5206 gives a 16-bit product.
   Sound $5000-$5007 two pulse channels (no sweep; envelope and length counter both run at 240 Hz), $5010/$5011 PCM, $5015 enables. */
let m5pm=3,m5cm=0,m5rb=0,m5xm=0,m5nt=[0,0,0,0],m5ft=0,m5fa=0,m5hi=0,m5last=0,m5ms=-1,m5p1=0,m5p2=0,m5cmp=0,m5ien=0,m5pend=0,m5in=0,m5cnt=0,m5ma=0,m5mb=0,
 m5se=0,m5ss=0,m5st=0,m5sy=0,m5s2=0,m5pcm=0,m5pcmRd=0,m5pcmIe=0,m5pcmIrq=0,m5fc=0;
const m5r=new Uint8Array(4),m5c=new Int32Array(12),m5p=new Int32Array(4),m5ex=new Uint8Array(1024),
 m5a=[0,1].map(()=>({en:0,len:0,halt:0,cst:0,vol:0,env:0,ediv:0,estart:0,tm:0,tp:0,seq:0,duty:0}));
const m5ok=()=>m5p1==2&&m5p2==1,m5irqU=()=>{irq=(m5pend&&m5ien)||m5pcmIrq?1:0};
function m5upd(){   /* the four 8 KB CPU slots: a value >= 0 is a PRG ROM offset, a value < 0 is PRG RAM at offset -(v+1) */
 const np=(prg.length>>13)||1,rom=b=>(b%np)*8192,ram=b=>-((b&7)*8192)-1,r=m5r,P=m5p;
 const one=(i,v)=>{P[i]=v&128?rom(v&127):ram(v&7)};
 if(m5pm==0){const b=r[3]&0x7c;for(let i=0;i<4;i++)P[i]=rom(b+i)}
 else if(m5pm==1||m5pm==2){
  const v=r[1];if(v&128){const b=v&0x7e;P[0]=rom(b);P[1]=rom(b+1)}else{const b=v&6;P[0]=ram(b);P[1]=ram(b+1)}
  if(m5pm==1){const b=r[3]&0x7e;P[2]=rom(b);P[3]=rom(b+1)}
  else{one(2,r[2]);P[3]=rom(r[3]&127)}}
 else{one(0,r[0]);one(1,r[1]);one(2,r[2]);P[3]=rom(r[3]&127)}}
function m5chr(a){   /* offset into chr for PPU address a (0-$1FFF) */
 const useB=m5ms<0?m5last:m5ms,c=m5c,m=m5cm;let b;
 if(useB){const s=a>>10&3;   /* set B has four registers that repeat for $1000-$1FFF */
  if(m==3)b=c[8+s];else if(m==2)b=c[9+(s>>1)*2]<<1|s&1;else b=c[11]<<2|s}
 else{const s=a>>10&7;
  if(m==3)b=c[s];else if(m==2)b=c[1+(s>>1)*2]<<1|s&1;else if(m==1)b=c[3+(s>>2)*4]<<2|s&3;else b=c[7]<<3|s}
 return(b%(chr.length>>10))*1024+(a&0x3ff)}
function m5chrS(a,set){m5ms=set;const o=m5chr(a);m5ms=-1;return o}
const m5NtRd=a=>{const s=m5nt[a>>10&3],o=a&0x3ff;
 if(s<2)return vram[s<<10|o];
 if(s==2)return m5xm<2?m5ex[o]:0;
 return o<0x3c0?m5ft:(m5fa&3)*0x55};
const m5NtWr=(a,d)=>{const s=m5nt[a>>10&3],o=a&0x3ff;
 if(s<2)vram[s<<10|o]=d;else if(s==2&&m5xm<2)m5ex[o]=d};
function m5Line(sl){   /* start of scanline sl, before the CPU runs it */
 if(sl>=240||!(mask&24)){m5in=0;return}
 if(!m5in){m5in=1;m5cnt=0;m5pend=0}
 else{m5cnt++;if(m5cnt==m5cmp)m5pend=1}
 m5irqU()}
function m5Rd(a){
 if(a>=0x8000){const o=m5p[a>>13&3],v=o>=0?prg[o+(a&0x1fff)]:sram[-o-1+(a&0x1fff)];
  if(m5pcmRd&&a<0xc000){if(v)m5pcm=v;else if(m5pcmIe){m5pcmIrq=1;m5irqU()}}   /* PCM read mode: what the CPU reads from $8000-$BFFF becomes the sample */
  return v}
 if(a>=0x6000)return sram[m5rb*8192+a-0x6000];
 if(a>=0x5c00)return m5xm>=2?m5ex[a-0x5c00]:bus;
 switch(a){
  case 0x5010:{const v=(m5pcmIrq?128:0)|m5pcmRd;m5pcmIrq=0;m5irqU();return v}
  case 0x5015:return(m5a[0].len>0?1:0)|(m5a[1].len>0?2:0);
  case 0x5204:{const v=(m5pend?128:0)|(m5in?64:0);m5pend=0;m5irqU();return v}
  case 0x5205:return m5ma*m5mb&255;
  case 0x5206:return m5ma*m5mb>>8&255}
 return bus}
function m5Wr(a,d){
 if(a>=0x8000){const o=m5p[a>>13&3];if(o<0&&m5ok())sram[-o-1+(a&0x1fff)]=d;return}
 if(a>=0x6000){if(m5ok())sram[m5rb*8192+a-0x6000]=d;return}
 if(a>=0x5c00){if(m5xm==2)m5ex[a-0x5c00]=d;else if(m5xm<2)m5ex[a-0x5c00]=m5in?d:0;return}
 if(a<0x5008){const c=m5a[a>>2&1],r=a&3;
  if(r==0){c.duty=d>>6;c.halt=d>>5&1;c.cst=d>>4&1;c.vol=d&15}
  else if(r==2)c.tp=c.tp&0x700|d;
  else if(r==3){c.tp=c.tp&255|(d&7)<<8;if(c.en)c.len=LEN[d>>3];c.estart=1;c.seq=0}
  return}
 if(a==0x5010){m5pcmRd=d&1;m5pcmIe=d>>7&1;if(!m5pcmIe)m5pcmIrq=0;m5irqU();return}
 if(a==0x5011){if(!m5pcmRd)m5pcm=d;return}
 if(a==0x5015){for(let i=0;i<2;i++){const c=m5a[i];c.en=d>>i&1;if(!c.en)c.len=0}return}
 if(a>=0x5114&&a<=0x5117){m5r[a-0x5114]=d;m5upd();return}
 if(a>=0x5120&&a<=0x5127){m5c[a-0x5120]=d|m5hi<<8;m5last=0;return}
 if(a>=0x5128&&a<=0x512b){m5c[8+a-0x5128]=d|m5hi<<8;m5last=1;return}
 switch(a){
  case 0x5100:m5pm=d&3;m5upd();break;
  case 0x5101:m5cm=d&3;break;
  case 0x5102:m5p1=d&3;break;
  case 0x5103:m5p2=d&3;break;
  case 0x5104:m5xm=d&3;break;
  case 0x5105:for(let i=0;i<4;i++)m5nt[i]=d>>(i*2)&3;break;
  case 0x5106:m5ft=d;break;
  case 0x5107:m5fa=d&3;break;
  case 0x5113:m5rb=d&7;break;
  case 0x5130:m5hi=d&3;break;
  case 0x5200:m5se=d>>7&1;m5ss=d>>6&1;m5st=d&31;break;
  case 0x5201:m5sy=d;break;
  case 0x5202:m5s2=d;break;
  case 0x5203:m5cmp=d;break;
  case 0x5204:m5ien=d>>7&1;m5irqU();break;
  case 0x5205:m5ma=d;break;
  case 0x5206:m5mb=d;break}}
function m5clk(){   /* once per CPU cycle: the pulse timers run every second cycle, the envelope and length counters at 240 Hz */
 if(++m5fc>=7458){m5fc-=7458;
  for(const c of m5a){
   if(c.estart){c.estart=0;c.env=15;c.ediv=c.vol}else if(c.ediv==0){c.ediv=c.vol;if(c.env>0)c.env--;else if(c.halt)c.env=15}else c.ediv--;
   if(!c.halt&&c.len>0)c.len--}}
 if(odd)for(const c of m5a){if(c.tm==0){c.tm=c.tp;c.seq=c.seq+1&7}else c.tm--}}
function m5v(){let s=0;for(const c of m5a)if(c.len&&(DUTY[c.duty]>>(7-c.seq)&1))s+=c.cst?c.vol:c.env;return s}
function m5Reset(){
 m5pm=3;m5cm=0;m5rb=0;m5xm=0;m5nt=[0,0,0,0];m5ft=m5fa=0;m5hi=0;m5last=0;m5ms=-1;m5p1=m5p2=0;m5cmp=m5ien=m5pend=m5in=m5cnt=0;m5ma=m5mb=0;
 m5se=m5ss=m5st=m5sy=m5s2=0;m5pcm=m5pcmRd=m5pcmIe=m5pcmIrq=0;m5fc=0;
 m5r.set([0,0,0,0xff]);m5c.fill(0);m5ex.fill(0);
 for(const c of m5a)Object.assign(c,{en:0,len:0,halt:0,cst:0,vol:0,env:0,ediv:0,estart:0,tm:0,tp:0,seq:0,duty:0});
 m5upd();irq=0}
const m5Snap=()=>({pm:m5pm,cm:m5cm,rb:m5rb,xm:m5xm,nt:m5nt.slice(),ft:m5ft,fa:m5fa,hi:m5hi,last:m5last,p1:m5p1,p2:m5p2,cmp:m5cmp,ien:m5ien,pend:m5pend,inf:m5in,cnt:m5cnt,ma:m5ma,mb:m5mb,
 se:m5se,ss:m5ss,st:m5st,sy:m5sy,s2:m5s2,pcm:m5pcm,pr:m5pcmRd,pie:m5pcmIe,pirq:m5pcmIrq,fc:m5fc,r:Array.from(m5r),c:Array.from(m5c),ex:b64(m5ex),a:JSON.parse(JSON.stringify(m5a))});
function m5Load(o){
 m5pm=o.pm&3;m5cm=o.cm&3;m5rb=o.rb&7;m5xm=o.xm&3;m5nt=o.nt.map(v=>v&3);m5ft=o.ft&255;m5fa=o.fa&3;m5hi=o.hi&3;m5last=o.last&1;m5ms=-1;m5p1=o.p1&3;m5p2=o.p2&3;
 m5cmp=o.cmp&255;m5ien=o.ien&1;m5pend=o.pend&1;m5in=o.inf&1;m5cnt=o.cnt|0;m5ma=o.ma&255;m5mb=o.mb&255;
 m5se=o.se&1;m5ss=o.ss&1;m5st=o.st&31;m5sy=o.sy&255;m5s2=o.s2&255;m5pcm=o.pcm&255;m5pcmRd=o.pr&1;m5pcmIe=o.pie&1;m5pcmIrq=o.pirq&1;m5fc=o.fc|0;
 m5r.set(o.r);m5c.set(o.c);m5ex.set(dec(o.ex,1024));
 o.a.forEach((c,i)=>Object.assign(m5a[i],c));
 m5upd();m5irqU()}
let dbgc=0;
/* ---- Famicom Disk System (shown to the rest of the emulator as mapper 20) ----
   Needs the FDS BIOS (8 KB, loaded by the user). Memory: 32 KB RAM at $6000-$DFFF, BIOS at $E000-$FFFF, 8 KB CHR RAM.
   Registers $4020-$4026 (timer IRQ, disk control) and $4030-$4033 (status), plus the FDS wavetable sound at $4040-$4097.
   The disk drive is modelled as a stream of bytes per disk side (gap, $80 marker, block, CRC) that passes the head at
   one byte per 149 CPU cycles. Based on the nesdev wiki pages for the FDS, the FDS disk format and FDS audio. */
let fdsBios=null,fdsLic=[],fdsSides=[],fdsRaw=[],fdsDirty=[],fdsPend=null,fdsIns=1,fdsSide=0,fdsTm=0,fd={},prevName='game.nes';
const fdsRam=new Uint8Array(32768),FDS_SPIN=50000,FDS_BYTE=149,FDS_AMP=.18,FDS_MV=[1,2/3,.5,.4];
const crcStep=(c,b)=>{c^=b;for(let i=0;i<8;i++)c=c&1?c>>1^0x8408:c>>1;return c};
const fsa0=()=>({on:0,wv:new Uint8Array(64),md:new Uint8Array(32),vGain:0,vSpd:0,vInc:0,vOff:1,mGain:0,mSpd:0,mInc:0,mOff:1,freq:0,eDis:0,halt:0,mFreq:0,mHalt:1,mFC:0,mCnt:0,wAcc:0,mAcc:0,mAdr:0,mVol:0,wWr:0,eSpd:0xe8,vT:0,mT:0,c16:0,cur:0,fo:0});
let fsa=fsa0();
const fdNew=()=>({rl:0,tc:0,tEn:0,tRep:0,tI:0,dI:0,io:0,dat:0,rdr:0,flag:0,irqEn:0,rd:1,crcEn:0,crcX:0,cw:0,scan:0,mOff:1,mir:0,ext:0,pos:0,gap:0,nr:1,spin:0,eoh:0,dly:FDS_BYTE,crc:0,lw:0});
const fdsIsDisk=d=>(d[0]==70&&d[1]==68&&d[2]==83&&d[3]==26)||(d.length>=65500&&d.length%65500==0&&d[0]==1&&String.fromCharCode(...d.subarray(1,15))=='*NINTENDO-HVC*');
const fdsIsBios=d=>d.length==8192&&(d[0x1ffd]>=0xe0);
/* The FlipNES look for the BIOS: new logo tiles ($1735, 768 bytes) and license message ($0D37, 224 bytes). Only these changes are stored here, not the BIOS:
   they are applied to the original BIOS the user loads, and only when those two areas still hold the original content (by checksum). */
const FDS_PATCH={logo:'//////////////////////////+AgICH////AH9/eHf/////AwMD/////wP7+wP///////Dw8PD////g7u7u7v/////8/Pz/////+Pv7+P//////Pz8//////z+/vz//////////////////////////////////////////////////4ODg4P///8Df39/f/////34+Ph7///98vb3d3f////8fHx8f////H9/f39//////gICAh////wB/f3h3/////wcHB/////8H9/cH///////g4ODh////4N/f3t3/////AAAA/////wD+/gD///////////////////////////////////////////+Hh4eAgICHh3d3eH9/eHd3////Dw8P/////w/v7w////Dw8PDw8PDw7u7u7u7u7u7///z8/Pz8/P/4+/v7+/v7//8/Pz8/Pz//Pr6+vr6+vv//AAAADw8P/wD///Dv7+///w8HB4eHh/8P9/f3d3d34OHh4eHh4eHe3d3d3d3d3R6OhsTg4PD47XV1u9/f7/cfHx8fHx8fH9/f39/f39/fh4eHgICAh4d3d3h/f3h3d////x8fH/////8f398f///h4eHg4OD//93d3t/fwP//////AAAA8PD//wD+/h7u7v//////////////////////////////////////////h4eHh/////93d3cH///////////////////////////w8PDw/////+7u7uD//////Pz8/P/////7+/v4/////z8/Pz//////vr6+Pv7+/v4PAAAADw8PD/D///Dv7+8PBwcHD//////39/cP/////+Hh4eH/////3d3dwf/////4/Pz+//////f7+/z/////Hx8fH//////f398f/////4eAgID/////eH9/AP//////BwcH/////wf39wf//////+Dg4P/////A39/A/////+AAAAH/////Hv7+Af//////////////////////////',text:'JCQkJCQkJCQkJCQkDxUSGRcOHCQkJCQkJCQkJCQkJCQkJCQkJA0SHBQkHCIcHQ4WJA4WHhUKHRIYFyQkJCQkJCQkJCQkJCQkJCQkJCQkJCQkJCQkJCQkJCQkJCQkJCQkJCQPFRIZFw4cJBIcJAokDwoXJBYKDQ4kJCQkJCQkJCQkJA4WHhUKHRgbJiQSHSQSHCQXGB0kFgoNDiQkJCQkJCQkGBskDhcNGBscDg0kCyIkFxIXHQ4XDRgmJCQkJCQkJCQOFxMYIiQiGB4bJBAKFg4cJiQkJCQkJCQkJCQkJCQ=',oh:['f38aaea7','d01950b'],ph:['2300f1e3','80a0fe8']};
let fdsBiosRaw=null,fdsPatchOn=true;try{fdsPatchOn=localStorage.getItem('flipnes:fdspatch')!='0'}catch(e){}
function fdsApplyPatch(){const r=fdsBiosRaw;if(!r){fdsBios=null;return 'none'}
 const L=r.subarray(0x1735,0x1735+768),T=r.subarray(0xd37,0xd37+224),hl=fnv(L),ht=fnv(T);
 fdsBios=r;
 if(!fdsPatchOn)return 'off';
 if(hl==FDS_PATCH.ph[0]&&ht==FDS_PATCH.ph[1])return 'already';
 if(hl!=FDS_PATCH.oh[0]||ht!=FDS_PATCH.oh[1])return 'unknown';   /* a different BIOS revision or an edited one: leave it alone */
 const q=r.slice();q.set(dec(FDS_PATCH.logo,768),0x1735);q.set(dec(FDS_PATCH.text,224),0xd37);fdsBios=q;return 'applied'}
function fdsSetBios(d,user){fdsBiosRaw=d.slice();const pr=fdsApplyPatch();if(user){prevName&&(romName=prevName);try{localStorage.setItem('flipnes:fdsbios',b64(fdsBiosRaw))}catch(e){}}
 if(fdsPend){const x=fdsPend;fdsPend=null;return fdsLoad(x)}
 msg('FDS BIOS loaded'+(user?' and remembered in this browser':'')+(pr=='applied'?' (FlipNES logo and license message applied)':pr=='unknown'&&fdsPatchOn?' (this BIOS revision is not the one the FlipNES logo is made for, so it is used as it is)':'')+'. Now load a .fds disk.')}
setTimeout(()=>{try{const b=localStorage.getItem('flipnes:fdsbios');if(b){fdsBiosRaw=dec(b,8192);fdsApplyPatch()}}catch(e){}},0);   /* after the page has finished loading */
/* disk side as stored in a .fds file (no gaps or CRCs) <-> the byte stream the drive reads */
function fdsBuild(raw){
 const o=[],gap=n=>{for(let i=0;i<n;i++)o.push(0)},G0=3538,G=122;
 const blk=(g,b)=>{gap(g);o.push(0x80);let c=crcStep(0,0x80);for(let i=0;i<b.length;i++){o.push(b[i]);c=crcStep(c,b[i])}o.push(c&255,c>>8)};
 let p=0;
 if(raw[0]==1){blk(G0,raw.subarray(0,56));p=56;
  if(raw[p]==2){blk(G,raw.subarray(p,p+2));p+=2;
   while(p+17<=raw.length&&raw[p]==3&&raw[p+16]==4){const sz=raw[p+13]|raw[p+14]<<8;blk(G,raw.subarray(p,p+16));p+=16;const e=Math.min(raw.length,p+1+sz);blk(G,raw.subarray(p,e));p=e}}}
 let e=raw.length;while(e>p&&raw[e-1]==0)e--;
 if(e>p)blk(p?G:G0,raw.subarray(p,e));   /* anything after the standard blocks (non-standard disks) goes in as one more block */
 gap(2048);return Uint8Array.from(o)}
function fdsDump(st){
 const out=new Uint8Array(65500);let o=0,i=0;
 const find=()=>{while(i<st.length&&st[i]==0)i++;if(i>=st.length)return false;i++;return true};
 const cp=n=>{for(let k=0;k<n&&o<65500;k++)out[o++]=st[i++];i+=2};
 if(!find()||st[i]!=1)return null;cp(56);
 if(!find()||st[i]!=2)return out;cp(2);
 while(find()&&st[i]==3){const sz=st[i+13]|st[i+14]<<8;cp(16);if(!find()||st[i]!=4)break;cp(1+sz)}
 return out}
/* Custom license screen. A disk carries the Nintendo license message as a 224 byte nametable file (KYODAKU-) and the BIOS refuses to boot
   it unless it matches the BIOS's own copy at $ED37. If the loaded BIOS has a different message than the standard one (a modified BIOS),
   this swaps that message into disks that carry the standard message, in memory only. Any other disk content is left alone, so the BIOS check
   still fails for it, and the original text is put back when a changed disk is saved. */
const FDS_STD_LIC='d01950b';
function fdsFindLic(r){let p=58;
 while(p+17<=r.length&&r[p]==3&&r[p+16]==4){const sz=r[p+13]|r[p+14]<<8;
  if((r[p+11]|r[p+12]<<8)==0x2800&&sz==224&&r[p+15]==2&&fnv(r.subarray(p+17,p+17+224))==FDS_STD_LIC)return p+17;   /* a 224 byte nametable file for $2800 that holds the standard message (normally named KYODAKU-) */
  p+=17+sz}
 return -1}
function fdsLicSwap(r){const own=fdsBios.subarray(0xd37,0xd37+224);
 if(fnv(own)==FDS_STD_LIC)return null;
 const o=fdsFindLic(r);if(o<0||fnv(r.subarray(o,o+224))!=FDS_STD_LIC)return null;
 const orig=r.slice(o,o+224),q=r.slice();q.set(own,o);return{q,o,orig}}
function fdsLoad(d){
 if(!fdsBios){fdsPend=d;return msg('This is a Famicom Disk System disk. Load the FDS BIOS first (the FDS BIOS button, an 8 KB disksys.rom). The disk will start as soon as it is loaded.')}
 const hdr=d[0]==70,off=hdr?16:0,n=hdr&&d[4]?d[4]:Math.floor((d.length-off)/65500);
 if(n<1||d.length<off+65500*n&&!(hdr&&d.length>off))return msg('That does not look like a valid .fds disk image.');
 fdsRaw=[];for(let i=0;i<n;i++){const r=new Uint8Array(65500);r.set(d.subarray(off+i*65500,Math.min(d.length,off+(i+1)*65500)));fdsRaw.push(r)}
 fdsLic=fdsRaw.map(fdsLicSwap);fdsSides=fdsRaw.map((r,i)=>fdsBuild(fdsLic[i]?fdsLic[i].q:r));fdsDirty=fdsRaw.map(()=>0);fdsIns=1;fdsSide=0;
 prg=fdsBios;chr=new Uint8Array(8192);chrRam=true;mapper=20;vert=1;hasRam=0;romBytes=null;fdsRam.fill(0);
 romId='fds'+fnv(d.subarray(0,Math.min(d.length,70000)));
 const sel=$('#fside');sel.innerHTML='';fdsRaw.forEach((r,i)=>sel.add(new Option('Disk '+((r[0x16]|0)+1)+', side '+(r[0x15]?'B':'A'),i)));sel.add(new Option('Eject',-1));sel.value=0;$('#fdsui').hidden=false;
 tasStop(true);wake();reset();running=true;paused=false;refreshSlots();CHEATS.reload();$('#dbg').hidden=true;$('#p').textContent='Pause';EDITOR.reset();HEX.reset();
 const custom=fnv(fdsBios.subarray(0xd37,0xd37+224))!=FDS_STD_LIC;
 msg('Running FDS disk ('+n+' side'+(n>1?'s':'')+'). Use the Disk menu to change sides when the game asks. Mapper 20 (FDS).'+
  (custom?(fdsLic[0]?' Custom license message applied.':' WARNING: this BIOS has a custom license message, but this disk does not carry the standard one, so the BIOS will probably stop with "disk trouble". Load a BIOS with the standard message (or the logo-only FlipNES BIOS) for this disk.'):''))}
function fdsReset(){fd=fdNew();fsa=fsa0();fLp=0;irq=0}
function fdsIrq(){irq=fd.tI|fd.dI?1:0}
function fdsByte(){
 const f=fd,st=fdsSides[fdsSide];
 if(!st||f.pos>=st.length){f.nr=1;f.eoh=1;f.pos=0;f.gap=0;f.spin=FDS_SPIN*4;return}   /* end of the disk: the drive rewinds */
 if(f.rd){const b=st[f.pos++];
  if(!f.crcEn){f.gap=0;f.crc=0;return}
  if(!f.gap){if(b){f.gap=1;f.crc=crcStep(0,b)}return}   /* skipping the gap; the first non-zero byte ends it */
  f.crc=crcStep(f.crc,b);f.rdr=b;f.flag=1;if(f.irqEn){f.dI=1;fdsIrq()}}
 else{let b;
  if(f.crcX){b=f.cw?f.crc>>8:f.crc&255;f.cw^=1}else{b=f.dat;if(f.crcEn)f.crc=crcStep(f.crc,b)}
  f.lw=b;st[f.pos++]=b;fdsDirty[fdsSide]=1;f.flag=1;if(f.irqEn){f.dI=1;fdsIrq()}}}
function fdsTick(c){const f=fd;
 if(f.tEn){let r=c;while(r>0&&f.tEn){if(f.tc==0){f.tI=1;f.tc=f.rl;if(!f.tRep)f.tEn=0;r--;fdsIrq()}else{const k=Math.min(f.tc,r);f.tc-=k;r-=k}}}
 if(!fdsIns||f.mOff||!f.scan)return;
 if(f.nr){f.spin-=c;if(f.spin<=0){f.nr=0;f.eoh=0;f.dly=FDS_BYTE}return}
 f.dly-=c;while(f.dly<=0){f.dly+=FDS_BYTE;fdsByte();if(f.nr)break}}
function fdsRd(a){
 if(a>=0xe000)return fdsBios[a-0xe000];
 if(a>=0x6000)return fdsRam[a-0x6000];
 const f=fd;
 switch(a){
  case 0x4030:{const v=(f.tI?1:0)|(f.flag?0x82:0)|(f.mir?8:0)|(f.rd&&f.crcEn&&f.crc?0x10:0)|(f.eoh?0x40:0);f.tI=0;f.dI=0;f.flag=0;fdsIrq();return v}
  case 0x4031:{const v=f.rdr;f.flag=0;f.dI=0;fdsIrq();return v}
  case 0x4032:return(bus&0xf8)|(fdsIns?0:1)|(f.nr||!fdsIns?2:0)|(fdsIns?0:4);
  case 0x4033:return f.ext&0x7f|0x80;
  case 0x4090:return fsa.vGain|0x40;
  case 0x4092:return fsa.mGain|0x40;
 }
 if(a>=0x4040&&a<0x4080)return(fsa.wWr?fsa.wv[a-0x4040]:fsa.wv[fsa.wAcc>>18&63])|0x40;
 return bus}
function fdsWr(a,d){
 if(a>=0x6000){if(a<0xe000)fdsRam[a-0x6000]=d;return}
 const f=fd;
 switch(a){
  case 0x4020:f.rl=f.rl&0xff00|d;break;
  case 0x4021:f.rl=f.rl&0xff|d<<8;break;
  case 0x4022:if(f.io&1){f.tRep=d&1;f.tEn=d>>1&1;if(f.tEn)f.tc=f.rl;else{f.tI=0;fdsIrq()}}break;
  case 0x4023:f.io=d&3;
   if(!(d&1)){f.tEn=0;f.tI=0;f.dI=0;fdsIrq();f.scan=0;f.mOff=1;f.rd=1;f.mir=0;vert=1;f.crcX=0;f.crcEn=0;f.irqEn=0;f.nr=1;f.gap=0}   /* disk registers off: the control register is held at its reset value ($06) */
   break;
  case 0x4024:if(f.io&1){f.dat=d;f.flag=0;f.dI=0;fdsIrq()}break;
  case 0x4025:{if(!(f.io&1))break;
   const was=f.scan&&!f.mOff,wasCrc=f.crcEn,wasX=f.crcX;
   f.scan=d&1;f.mOff=d>>1&1;f.rd=d>>2&1;f.mir=d>>3&1;f.crcX=d>>4&1;f.crcEn=d>>6&1;f.irqEn=d>>7&1;
   vert=f.mir?0:1;f.dI=0;fdsIrq();
   const act=f.scan&&!f.mOff;
   if(act&&!was){f.nr=1;f.spin=FDS_SPIN;f.pos=0;f.gap=0;f.dly=FDS_BYTE;f.crc=0}   /* motor started: head returns to the start of the disk */
   else if(!act)f.nr=1;
   if(!f.crcEn){f.gap=0;f.crc=0}else if(!wasCrc)f.crc=!f.rd&&f.lw==0x80?crcStep(0,0x80):0;
   if(f.crcX&&!wasX)f.cw=0;
   break}
  case 0x4026:f.ext=d;break;
 }
 if(a>=0x4040&&a<0x4098)faWr(a,d)}
function faWr(a,d){const x=fsa;if(!(fd.io&2))return;
 if(a<0x4080){if(x.wWr)x.wv[a-0x4040]=d&63;return}
 switch(a){
  case 0x4080:x.vSpd=d&63;x.vInc=d>>6&1;x.vOff=d>>7&1;if(x.vOff)x.vGain=d&63;x.vT=8*(x.vSpd+1)*(x.eSpd+1);break;
  case 0x4082:x.freq=x.freq&0xf00|d;break;
  case 0x4083:x.freq=x.freq&0xff|(d&15)<<8;x.eDis=d>>6&1;x.halt=d>>7&1;if(x.halt)x.wAcc=0;if(x.eDis){x.vT=8*(x.vSpd+1)*(x.eSpd+1);x.mT=8*(x.mSpd+1)*(x.eSpd+1)}break;
  case 0x4084:x.mSpd=d&63;x.mInc=d>>6&1;x.mOff=d>>7&1;if(x.mOff)x.mGain=d&63;x.mT=8*(x.mSpd+1)*(x.eSpd+1);break;
  case 0x4085:x.mCnt=(d&127)>=64?(d&127)-128:d&127;break;
  case 0x4086:x.mFreq=x.mFreq&0xf00|d;break;
  case 0x4087:x.mFreq=x.mFreq&0xff|(d&15)<<8;x.mFC=d>>6&1;x.mHalt=d>>7&1;if(x.mHalt)x.mAcc&=0x3e000;break;
  case 0x4088:if(x.mHalt){x.md[x.mAcc>>13&31]=d&7;x.mAcc=(x.mAcc&0x1fff)|((x.mAcc>>13&31)+1&31)<<13}break;
  case 0x4089:x.mVol=d&3;x.wWr=d>>7&1;break;
  case 0x408a:x.eSpd=d;break;
 }}
function faClock(){const x=fsa;
 if(!(fd.io&2)){x.fo=0;return}
 if(!x.eDis&&!x.halt&&x.eSpd){
  if(!x.vOff&&--x.vT<=0){x.vT=8*(x.vSpd+1)*(x.eSpd+1);if(x.vInc){if(x.vGain<32)x.vGain++}else if(x.vGain>0)x.vGain--}
  if(!x.mOff&&--x.mT<=0){x.mT=8*(x.mSpd+1)*(x.eSpd+1);if(x.mInc){if(x.mGain<32)x.mGain++}else if(x.mGain>0)x.mGain--}}
 if((x.c16=x.c16+1&15)!=0)return;
 /* modulation unit: steps through the 32 entry table and nudges the 7-bit mod counter */
 if(!x.mHalt){const old=x.mAcc>>12;x.mAcc=x.mAcc+x.mFreq&0x3ffff;
  if(x.mFC||x.mAcc>>12!=old){switch(x.md[x.mAcc>>13&31]){case 1:x.mCnt+=1;break;case 2:x.mCnt+=2;break;case 3:x.mCnt+=4;break;case 4:x.mCnt=0;break;case 5:x.mCnt-=4;break;case 6:x.mCnt-=2;break;case 7:x.mCnt-=1;break}
   x.mCnt&=127;if(x.mCnt>=64)x.mCnt-=128}}
 if(x.halt){x.wAcc=0}
 else{let t=x.mCnt*x.mGain;if((t&15)&&!(t&0x800))t+=0x20;t+=0x400;t=t>>4&255;x.wAcc=x.wAcc+(x.freq*t&0xfffff)&0xffffff}
 if(!x.wWr)x.cur=x.wv[x.wAcc>>18&63];
 x.fo=(x.cur-32)/32*(Math.min(x.vGain,32)/32)*FDS_MV[x.mVol]*FDS_AMP}
const fdsSnap=()=>({fd,ins:fdsIns,side:fdsSide,sa:{...fsa,wv:Array.from(fsa.wv),md:Array.from(fsa.md)},ram:b64(fdsRam)});
const fdsDecode=o=>({fd:{...fdNew(),...o.fd},ins:o.ins?1:0,side:Math.min(Math.max(o.side|0,0),Math.max(0,fdsSides.length-1)),sa:{...fsa0(),...o.sa,wv:Uint8Array.from(o.sa.wv),md:Uint8Array.from(o.sa.md)},ram:dec(o.ram,32768)});
function fdsApply(z){fd=z.fd;fdsIns=z.ins;fdsSide=z.side;fsa=z.sa;fdsRam.set(z.ram);fdsIrq();
 const sel=$('#fside');if(sel)sel.value=fdsIns?fdsSide:-1}
function fdsSaveDisk(){
 if(!fdsRaw.length)return;
 const n=fdsRaw.length,out=new Uint8Array(16+65500*n);out.set([70,68,83,26,n]);
 let lost=0;for(let i=0;i<n;i++){let r=fdsRaw[i];if(fdsDirty[i]){const t=fdsDump(fdsSides[i]);if(t){r=t;if(fdsLic[i])r.set(fdsLic[i].orig,fdsLic[i].o)}else lost=1}out.set(r,16+65500*i)}
 const a=document.createElement('a'),name=romName.replace(/\.(fds|nes)$/i,'')+'_saved.fds';
 a.href=URL.createObjectURL(new Blob([out],{type:'application/octet-stream'}));a.download=name;document.body.appendChild(a);a.click();
 setTimeout(()=>{URL.revokeObjectURL(a.href);a.remove()},2000);
 msg('Saved '+name+(lost?' (one changed side could not be read back, so its original data was kept).':'.'))}
function dbgTick(){
 if(mapper!=63||!$('#dbg').open||++dbgc%10)return;
 const w=[...m63p].map((o,k)=>'$'+(0x8000+k*0x2000).toString(16).toUpperCase()+': '+(o<0?'open bus':'8 KiB page '+(o>>13)));
 $('#dbgt').textContent='Latch: $'+m63l.toString(16).toUpperCase().padStart(4,'0')+'   ('+m63n+' writes)\n'+w.join('\n')+
  '\nMirroring: '+(vert?'vertical':'horizontal')+'   CHR protect bit: '+(cpro?'set (not enforced)':'clear')+
  '\nROM: '+(prg.length>>13)+' pages of 8 KiB   open-bus reads: '+m63ob+
  '\nLast latch writes (address @ PC):\n  '+(m63log.join('\n  ')||'none')}
const ntA=a=>{const n=a>>10&3;return((one>=0?one:vert?n&1:n>>1)<<10)|(a&0x3ff)};
function ppuRd(a){a&=0x3fff;
 if(a<0x2000)return chr[mapper==4?mmcChr(a):mapper==1?m1chr(a):mapper==90?jyC[a>>10]+(a&0x3ff):mapper==5?m5chr(a):(mapper==3?chrB<<13:0)+a];
 if(a<0x3f00)return mapper==90?jyNtRd(a):mapper==5?m5NtRd(a):vram[ntA(a)];
 a&=31;if((a&0x13)==0x10)a&=15;return pram[a]}
function ppuWr(a,d){a&=0x3fff;
 if(a<0x2000){if(chrRam)chr[mapper==4?mmcChr(a):mapper==1?m1chr(a):mapper==90?jyC[a>>10]+(a&0x3ff):mapper==5?m5chr(a):a]=d}
 else if(a<0x3f00){if(mapper==90)jyNtWr(a,d);else if(mapper==5)m5NtWr(a,d);else vram[ntA(a)]=d}
 else{a&=31;if((a&0x13)==0x10)a&=15;pram[a]=d}}
const rendNow=()=>{if(!(mask&24))return false;const L=Math.floor(pdot/341)%SL;return L<240||L==SL-1};   /* rendering is on and the PPU is on a visible or pre-render line */
/* $2007 advances v by 1 or 32. While rendering it instead does a coarse X step and a Y step at once, as the PPU's own scrolling logic does. */
function incV(){if(!rendNow()){v=(v+(ctrl&4?32:1))&0x7fff;return}
 if((v&31)==31)v=(v&~31)^0x400;else v++;
 if((v&0x7000)!=0x7000)v+=0x1000;else{v&=~0x7000;let y=(v&0x3e0)>>5;if(y==29){y=0;v^=0x800}else if(y==31)y=0;else y++;v=v&~0x3e0|y<<5}
 v&=0x7fff}
function ppuR(r){ppuSync();
 if(r==2){let s=vbl<<7|s0<<6|ovf<<5|pb&31;
  const cur=Math.floor(pdot)-1;   /* the dot this read lands on */
  if(!vSetD&&cur>=82181){vSetD=1;nmi=0;icN=0}   /* read one dot before vblank: flag stays clear and the frame has no NMI */
  else if(vSetD&&cur<=82183&&cur>=82182){nmi=0;icN=0}   /* read on the dot vblank starts, or just after: flag is seen, NMI is suppressed */
  vbl=0;nOc=0;w=0;pset(s,0xe0);return s}
 if(r==4){let q=oam[oa]&((oa&3)==2?0xe3:255);
  if(mask&24&&!bySpr){ppuRun(Math.floor(pdot)+DE_SO+SK4);const cd=Math.floor(pdot)-1+SK4,L0=Math.floor(cd/341),d=cd-L0*341,L=L0%SL;
   if(L<240||L==SL-1){if(d>=257&&d<=320){const st=(d-257)&7;q=sec[(((d-257)>>3)*4+(st>3?3:st)-secSkip)&31]}else if(d>320&&secSkip)q=sec[(32-secSkip)&31];else q=cpBuf}}   /* rendering: the byte the evaluation just read (dots 1-64: the $FF clear), or secondary OAM during the sprite fetches */
  else if(mask&24){const L0=Math.floor(pdot/341),d=pdot-L0*341,L=L0%SL;if((L<240||L==SL-1)&&((d>=.5&&d<64.5)||(d>=256.5&&d<320.5)))q=255;   /* also dots 257-320: sprite fetches read the (empty) sprite buffer */
  
   else if(L<240&&d>=64.5&&d<256.5)q=oam[(Math.floor((d-64.5)/2)*4)&255]}   /* dots 65-256: the byte sprite evaluation is looking at (one sprite's Y per 2 dots) */   /* while rendering, dots 1-64 of a line read the sprite buffer being cleared: always $FF */
  pset(q,255);return q}
 if(r==7){const a=v&0x3fff;let o;if(mk&24&&(ey<240||ey==SL-1)){rdAbs=ey*341+ex;rdAd=a}
  if(a>=0x3f00){o=ppuRd(a);if(mask&1)o&=0x30;buf=mapper==90?jyNtRd(a):mapper==5?m5NtRd(a):vram[ntA(a)]}else{o=buf;const rv=ppuRd(a);if(mk&24&&(ey<240||ey==SL-1)){ppuRun(Math.floor(pdot)+DE_SO+K7);buf=busV}else buf=rv}
  incV();if(a>=0x3f00){pset(o,0x3f);o=o&0x3f|pb&0xc0}else pset(o,255);return o}
 return pb}
function ppuW(r,d){ppuSync();pset(d,255);
 if((r<2||r==5||r==6)&&cyc<pRstUntil)return;   /* PPU reset flag: these writes are ignored */
 switch(r){
 case 0:if(!(ctrl&128)&&(d&128)&&nOc)nmi=1;
  if(ctrl&128&&!(d&128)&&nSet&&pdot>=82182&&pdot<82185)nmi=0;   /* switching NMI off within about 2 dots of the line rising still stops it: the CPU hasn't latched the edge yet */
  ctrl=d;t=t&0x73ff|(d&3)<<10;break;
 case 1:oamCorr(mask,d,Math.floor(pdot));mask=d;mkP=d;mkAt=Math.floor(pdot)+DE_SO+DE_MD;if(!DE_MD){mk=d;mkP=-1}break;
 case 3:oa=d;break;
 case 4:if(rendNow())oa=((oa&0xfc)+4)&255;   /* while rendering the write is blocked and only the upper 6 bits of the address step */
  else{oam[oa]=d;oa=oa+1&255}break;
 case 5:if(!w){t=t&0x7fe0|d>>3;fx=d&7}else t=t&0xc1f|(d&7)<<12|(d&0xf8)<<2;w^=1;break;
 case 6:if(!w)t=t&0xff|(d&0x3f)<<8;else{t=t&0x7f00|d;if(DE_VD){vP=t;vPAt=Math.floor(pdot)+DE_SO+DE_VD}else v=t}w^=1;break;
 case 7:ppuWr(v&0x3fff,d);incV()}}

let oaEv=0,evNext=0,rstNext=1e9;   /* oaEv: the OAM address when dot 65 of the previous line went by, which is when this line's sprites are evaluated */
/* ---- Dot-accurate background pipeline ----
   The PPU is run dot by dot, lazily: whenever the CPU touches a PPU register (or a mapper register, or OAM DMA) the PPU first catches up to
   that exact dot. Background tiles go through the real pipeline: fetches on the 8-dot cadence, 16-bit pattern and 8-bit attribute shift
   registers that only move while rendering is on (so they go stale when it is switched off mid-line), v incremented on its real dots,
   horizontal/vertical copies from t, and the pre-render line one dot short on odd frames. Sprites are looked up per line (they are
   evaluated on dot 257 of the line before) into 8 slots with X counters and pattern shifters, and sprite 0 hit is decided pixel by pixel. */
let ey=0,ex=0,oddF=0,bgLo=0,bgHi=0,atLo=0,atHi=0,latL=0,latH=0,ntL=0,atL=0,loL=0,hiL=0,dNA=0,atA=0,atS=0,paA=0;
let rdAbs=-1e9,rdAd=0,hiA=0;   /* a CPU $2007 read during rendering: the dot it landed on and the address it used */
let mk=0,mkP=-1,mkAt=0,vP=-1,vPAt=0;      /* mk: the $2001 value the pipeline sees (a write reaches it MD dots late); vP: a pending $2006 copy t->v */
const sLo=new Uint8Array(64),sHi=new Uint8Array(64),sAt=new Uint8Array(64),sXc=new Uint8Array(64),REV=new Uint8Array(256).map((_,i)=>{let r=0;for(let b=0;b<8;b++)if(i>>b&1)r|=128>>b;return r});
let sCnt=0,s0f=false;   /* sprite slots: pattern shifters, attribute and X counter of each sprite found for this line */
let mxM=0,mxAt=0,mxLo=0,mxHi=0;   /* MMC5: this tile's attribute and pattern bytes came from ExRAM (split screen / extended attributes) */
let DE_SO=0,DE_MD=3,DE_VD=3,DE_SI=1;
function ppuSync(){ppuRun(Math.floor(pdot)+DE_SO)}
const deRd=a=>{if(mapper!=5)return ppuRd(a);m5ms=ctrl&32?1:-1;const r=ppuRd(a);m5ms=-1;return r};   /* MMC5: with 8x16 sprites the background reads CHR register set B */
/* MMC5 vertical split and extended attributes: work out tile i of display line ly from ExRAM (what renderLine used to do per tile) */
function deM5(x,y){
 mxM=0;
 const i=x>=321?(x<=328?0:1):((x-1)>>3)+2,ly=x>=321?(y==SL-1?0:y+1):y;
 if(m5se&&(m5ss?i>=m5st:i<m5st)){
  const sy=(m5sy+ly)%240,rr=sy>>3,e=i&31,o=((((m5s2|m5hi<<8)%((chr.length>>12)||1))<<12)|(m5ex[rr<<5|e]*16+(sy&7)));
  ntL=m5ex[rr<<5|e];mxAt=m5ex[0x3c0|(rr>>2)<<3|e>>2]>>((rr&2)<<1|e&2)&3;mxLo=chr[o];mxHi=chr[o+8];mxM=1;return 1}
 if(m5xm==1){
  const cxx=v&31,cy=v>>5&31,n=v>>10&3,eb=m5ex[cy<<5|cxx],tile=ppuRd(0x2000|n<<10|cy<<5|cxx);
  const o=((((eb&63)|m5hi<<6)%((chr.length>>12)||1))<<12)|(tile*16+(v>>12&7));
  ntL=tile;mxAt=eb>>6;mxLo=chr[o];mxHi=chr[o+8];mxM=1;return 1}
 return 0}
function ppuRun(tgt){
 if(tgt>SL*341)tgt=SL*341;   /* never run past the end of the frame; the next frame() starts the engine over at line 0 */
 let y=ey,x=ex,cur=y*341+x;
 while(cur<tgt){
  if(mkP>=0&&cur>=mkAt){mk=mkP;mkP=-1}
  if(vP>=0&&cur>=vPAt){v=vP;vP=-1}
  if(y>=240&&y<SL-1){   /* vblank lines: nothing is drawn or fetched, jump ahead */
   let nx=(y+1)*341;if(nx>tgt)nx=tgt;
   if((mkP>=0&&mkAt<nx)||(vP>=0&&vPAt<nx)){nx=Math.min(nx,Math.min(mkP>=0?mkAt:1e9,vP>=0?vPAt:1e9));if(nx<=cur)nx=cur+1}
   cur=nx;y=(cur/341)|0;x=cur-y*341;continue}
  const pre=y==SL-1;
  if(x>=258&&x<321&&(bySpr||!(mk&24))){   /* hblank dots with no fetches or output: skip to the next dot that does something */
   let nx=y*341+321;
   if(pre){if(x<280)nx=y*341+280;else if(x<=304)nx=0}
   if(nx){if(nx>tgt)nx=tgt;
    const pm=Math.min(mkP>=0?mkAt:1e9,vP>=0?vPAt:1e9);if(pm<nx)nx=Math.max(pm,cur+1);
    if(!bySpr)for(let q=cur;q<nx;q++){const xx=q-y*341;if(xx>=257&&xx<=320&&((xx-257)&7)<4)secSkip++}
    cur=nx;x=cur-y*341;continue}}
  if(x==0)secSkip=0;
  if(x>0){
   const m=mk;
   if(x==321&&m&24)oFz=1;   /* the sprite fetch steps the 5-bit OAM2 address 32 times; the wrap back to 0 (after slot 7's last byte, dot 320) raises the freeze flag until the next reset */
   if(m&24&&(x==63||x==255||x==339))oFz=0;   /* the OAM2 address (and its frozen flag) are reset on these dots, but only if rendering is on */
   if(x==339&&!(m&24))sXc.fill(0);   /* sprite shifters are armed on dot 339; with rendering off then, their X positions count as 0 and they output as soon as rendering returns */
   if(m&24&&!bySpr&&(y<240||pre)){if(x<=256){if(!pre)sprEv(x,y);else if(x<=64){sec[(x-1)>>1]=255;sCount=0;s0Vis=0}}else if(x<=320){oa=0;if(x>=264&&!((x-264)&7))sprLd((x-264)>>3,y,pre);   /* a slot's shifters load when its pattern fetch ends (dot 264+8k), so rendering must still be on then */{const ph=(x-257-BD)&7;if(ph==1||ph==3)busV=ppuRd(0x2000|(x==258?vPre:v)&0xfff);else if(ph==5)busV=bLo;else if(ph==7)busV=bHi}}}
   if(x<=256&&!pre){   /* draw the pixel of dot x */
    const px=x-1;let idx=0;
    if(m&8&&(px>=8||m&2||byL8)){const sh=15-fx,c=(bgHi>>sh&1)<<1|(bgLo>>sh&1);
     if(c)idx=((atHi>>(7-fx)&1)<<1|(atLo>>(7-fx)&1))<<2|c}
    let sv=0,sbk=0,z=0;
    for(let i=0,nS=bySpr?sCnt:8;i<nS;i++){   /* sprite X counters run on every dot; a slot's shifters only move while rendering is on */
     if(sXc[i]>0){sXc[i]--;continue}
     const b=(sHi[i]>>7&1)<<1|(sLo[i]>>7&1);
     if(m&24){sLo[i]=sLo[i]<<1&255;sHi[i]=sHi[i]<<1&255}
     if(b&&!sv){sv=16|(sAt[i]&3)<<2|b;sbk=sAt[i]>>5&1;if(i==0&&s0f)z=1}}
    if(!(m&16)||(px<8&&!(m&4)&&!byL8)){sv=0;z=0}
    if(z&&idx&&px<255&&(m&24)==24)s0=1;
    if(sv&&(!sbk||!idx))idx=sv;
    const k=pram[idx]&(m&1?0x30:63)|(m>>5&7)<<6,o=y*256+px;pxi[o]=k;fb[o]=pcol(k)}
   if(m&24){
    if(x>=338)busV=ppuRd(0x2000|v&0xfff);
    if(x<=256||(x>=321&&x<=337)){
     const ph=x&7;
     if(ph==1){if((x>=9&&x<=257)||x==329||x==337){bgLo=bgLo&0xff00|loL;bgHi=bgHi&0xff00|hiL;latL=atL&1;latH=atL>>1}}
     if(x<=257||(x>=322&&x<=336)){bgLo=(bgLo<<1|DE_SI)&0xffff;bgHi=(bgHi<<1|DE_SI)&0xffff;atLo=(atLo<<1|latL)&255;atHi=(atHi<<1|latH)&255}
     if(x<=337){
      switch(ph){
       case 1:dNA=(rdAd<0x3000?0:cur-rdAbs)==1?0x3f00|rdAd&15:0x2000|v&0xfff;break;
       case 2:if(mapper==5&&(m5se||m5xm==1)&&deM5(x,y))break;mxM=0;ntL=busV=ppuRd(dNA);break;
       case 3:atA=(rdAd<0x3000?0:cur-rdAbs)==1?0x3f00|rdAd&15:0x23c0|v&0xc00|v>>4&0x38|v>>2&7;atS=v>>4&4|v&2;break;
       case 4:atL=mxM?mxAt:(busV=ppuRd(atA))>>atS&3;break;
       case 5:paA=(rdAd<0x3000?0:cur-rdAbs)==1?0x3f00|rdAd&15:(ctrl&16?0x1000:0)+ntL*16+(v>>12&7);break;
       case 7:hiA=(rdAd<0x3000?0:cur-rdAbs)==1?0x3f00|rdAd&15:paA+8;break;
       case 6:loL=mxM?mxLo:(busV=deRd(paA));break;
       case 0:hiL=mxM?mxHi:deRd(hiA);
        if(x<=256||x==328||x==336){if((v&31)==31){v&=~31;v^=0x400}else v++}
        break}}}
    if(x==256){
     if((v&0x7000)!=0x7000)v+=0x1000;
     else{v&=~0x7000;let cy=(v&0x3e0)>>5;if(cy==29){cy=0;v^=0x800}else if(cy==31)cy=0;else cy++;v=v&~0x3e0|cy<<5}}
    else if(x==257){vPre=v;v=v&~0x41f|t&0x41f;if(bySpr)deSpritesB(pre?0:y+1)}
    else if(pre&&x==280)v=v&~0x7be0|t&0x7be0;
    else if(pre&&x>280&&x<=304)v=v&~0x7be0|t&0x7be0}
   if(pre&&x==339&&oddF&&SL==262&&(m&8)){x=340;cur++;debt-=1/DOT}}
  x++;cur++;if(x>=341){x=0;y++}}
 ey=y;ex=x}
/* sprite lookup for line L, done at dot 257 of the line before. Evaluation starts at the OAM address seen at dot 65, so a misaligned address reads every
   sprite from shifted bytes and the first one read counts as sprite 0. */
/* ---- Dot-accurate sprite evaluation (replaces the old once-per-line lookup) ----
   Dots 1-64 clear secondary OAM to $FF. Dots 65-256 evaluate: odd dots read a byte of primary OAM at the OAM address, even dots test or
   copy it. The address is the hardware's own counter (bits 7-2 = n, bits 1-0 = m), so $2003/$2004 accesses and a misaligned start affect it.
   Once 8 sprites are found the check goes on with the n+1,m+1 overflow bug. Dots 257-320 reload OAMADDR with 0 and fetch the 8 sprites
   from secondary OAM into the slot shifters; a slot is only reloaded when rendering is on at its fetch, so it can go stale. */
const sec=new Uint8Array(32),oamCr=new Uint8Array(32);let oamEn=0;
function oamCorr(a,b,cur){
 const was=a&24,is=b&24;if(was==is||(was&&is))return;
 if(is){oamEn=cur;return}
 let dur=cur-oamEn;if(dur<0)dur+=SL*341;
 if(dur>=32)for(let r=1;r<32;r++)if(oamCr[r]){oamCr[r]=0;for(let i=0;i<8;i++)oam[r*8+i]=oam[i]}
 let y=(cur/341)|0;const x=cur-y*341;y%=SL;
 if((y<240||y==SL-1)&&x>=1&&x<=256)oamCr[(x+1>>3)&31]=1}
let oFz=0;   /* OAM2 address freeze: raised when secondary OAM fills; only cleared by the address resets at dots 63, 255 and 339 *while rendering is on* */
let seA=0,inRg=0,cpDone=0,cpBuf=0,s0Add=0,ovBug=0,sCount=0,s0Vis=0,sp0N=0,fcDone=0,rdA=0;
function sprEv(x,y){
 if(x<=64){cpBuf=255;sec[(x-1)>>1]=255;return}
 if(x==65){s0Add=0;inRg=0;seA=0;ovBug=0;cpDone=0;fcDone=0;sp0N=oa>>2}
 else if(x==256){s0Vis=s0Add;sCount=seA>>2}
 if(x&1){if(!cpDone)rdA=oa;cpBuf=oam[oa]&((oa&3)==2?0xe3:255);if(seA>=32&&!cpDone&&(inRg||(y-cpBuf>=0&&y-cpBuf<(ctrl&32?16:8))))ovf=1;return}   /* the overflow flag rises on the dot the byte is read */
 if(cpDone){oa=oa+4&255;cpBuf=seA>=32?sec[seA&31]:oam[rdA]&((rdA&3)==2?0xe3:255);return}
 if(!inRg){const d=y-cpBuf;if(d>=0&&d<(ctrl&32?16:8)){inRg=1;if(seA<32&&(oa>>2)==sp0N)s0Add=1}}
 if(seA<32){
  sec[seA]=cpBuf;
  if(inRg){
   if(!seA&&0){}
   oa=oa+1&255;seA++;if(seA>=32)oFz=1;
   if(!(seA&3)){inRg=0;if(!fcDone){fcDone=1;oa=oa&0xfc|(oa&3)>>1}if(!(oa>>2))cpDone=1}}
  else{oa=oa+4&255;if(!(oa>>2))cpDone=1}}
 else{
  cpBuf=sec[seA&31];
  if(inRg){
   ovf=1;oa=oa+1&255;
   if(ovBug==0)ovBug=3;
   else{ovBug--;if(ovBug==0){cpDone=1;oa=oa&0xfc}}}
  else{oa=(oa+4&255)&0xfc|(oa+1&3);if(!(oa>>2))cpDone=1}}}
/* dots 264, 272 ... 320: slot k takes its sprite from secondary OAM (or goes empty) */
function sprLd(k,y,pre){
 const b=k<<2;
 if(mapper==5)m5ms=ctrl&32?0:-1;
 /* A frozen OAM2 address stays at 0, so all four bytes of every slot are read from secondary OAM byte 0 (C1 24 00 FF reads as C1 C1 C1 C1); a slot then holds a sprite only if that byte puts it in range */
 const fz=oFz&&!pre,ry=y-sec[0];
 if(fz?(ry>=0&&ry<(ctrl&32?16:8)):k<sCount){
  const sy=fz?sec[0]:sec[b],tl=fz?sec[0]:sec[b+1],at=fz?sec[0]&0xe3:sec[b+2],ox=fz?sec[0]:sec[b+3],big=ctrl&32,r=y-sy;let pa;
  if(!big){const rw=(at&128?7-(r&7):r&7);pa=(ctrl&8?0x1000:0)+tl*16+rw}
  else{const rw=(at&128?15-(r&15):r&15);pa=(tl&1)*0x1000+(tl&0xfe)*16+(rw&8)*2+(rw&7)}
  let lo=ppuRd(pa),hi=ppuRd(pa+8);
  if(at&64){lo=REV[lo];hi=REV[hi]}
  bLo=at&64?REV[lo]:lo;bHi=at&64?REV[hi]:hi;
  sLo[k]=lo;sHi[k]=hi;sAt[k]=at;sXc[k]=ox;if(k==0)s0f=!!s0Vis}
 else{const r=(y-255)&(ctrl&32?15:7);let pa;if(ctrl&32)pa=0x1000+0xfe*16+(r&8)*2+(r&7);else pa=(ctrl&8?0x1000:0)+0xff*16+r;bLo=ppuRd(pa);bHi=ppuRd(pa+8);sLo[k]=0;sHi[k]=0;sAt[k]=0;sXc[k]=255;if(k==0)s0f=false}
 m5ms=-1}
function deSpritesB(L){
 sCnt=0;s0f=false;
 if(L>=240||!(mk&16))return;
 const h=ctrl&32?16:8,ob=oaEv;let cnt=0,mm=ob&3;
 if(mapper==5)m5ms=ctrl&32?0:-1;   /* MMC5: sprites read CHR register set A */
 for(let i=0;i<64;i++){
  if(cnt>=8&&!bySpr){   /* the hardware overflow check: once 8 sprites are found it tests one byte per sprite, stepping the byte offset along with the sprite number */
   const r2=L-(oam[((((ob>>2)+i)&63)<<2|mm)&255]+1);
   if(r2>=0&&r2<h){ovf=1;break}
   mm=mm+1&3;continue}
  const ba=ob+i*4,sy=oam[ba&255]+1,at=oam[ba+2&255],ox=oam[ba+3&255],tl=oam[ba+1&255];let row=L-sy;
  if(row<0||row>=h)continue;
  if(++cnt>8){ovf=1;if(!bySpr)break}
  if(at&128)row=h-1-row;
  const pa=h==8?(ctrl&8?0x1000:0)+tl*16+row:(tl&1)*0x1000+(tl&0xfe)*16+(row&8)*2+(row&7);
  let lo=ppuRd(pa),hi=ppuRd(pa+8);
  if(at&64){lo=REV[lo];hi=REV[hi]}
  sLo[sCnt]=lo;sHi[sCnt]=hi;sAt[sCnt]=at;sXc[sCnt]=ox;if(i==0)s0f=true;sCnt++}
 m5ms=-1}
/* start of a frame at dot 0 of line 0: put the pipeline back to the state a real PPU is in after the pre-render line */
function deReset(){ey=ex=0;bgLo=bgHi=atLo=atHi=latL=latH=ntL=atL=loL=hiL=0;mk=mask;mkP=-1;vP=-1;sCnt=0;s0f=false;mxM=0}
/* an old save state has no pipeline registers: fetch the first two tiles of line 0 from v (old convention: v points at tile 0) */
function dePrime(){
 deReset();
 for(let k=0;k<2;k++){
  const nt=ppuRd(0x2000|v&0xfff),at=ppuRd(0x23c0|v&0xc00|v>>4&0x38|v>>2&7)>>(v>>4&4|v&2)&3,pa=(ctrl&16?0x1000:0)+nt*16+(v>>12&7);
  bgLo=bgLo&0xff00|deRd(pa);bgHi=bgHi&0xff00|deRd(pa+8);latL=at&1;latH=at>>1;
  if(k==0){bgLo<<=8;bgHi<<=8;atLo=latL?255:0;atHi=latH?255:0}
  if((v&31)==31){v&=~31;v^=0x400}else v++}}

const nz=x=>{p=p&0x7d|(x&128)|(x?0:2)};
const fp=()=>{const v=rd(pc);pc=pc+1&0xffff;return v};   /* fetch a byte at PC and advance it, wrapping at $FFFF */
const push=x=>{wr(0x100+sp,x);sp=sp-1&255};
const pull=()=>{sp=sp+1&255;return rd(0x100+sp)};
function adc(x){const s=A+x+(p&1);p=p&0x3c|(s>255?1:0)|((~(A^x)&(A^s)&128)?64:0);A=s&255;nz(A)}
function cmp(r,x){p=p&0x7c|(r>=x?1:0);nz(r-x&255)}
function sh(k,x){let c,r;
 if(k==0){c=x>>7;r=x<<1&255}else if(k==1){c=x>>7;r=(x<<1|p&1)&255}
 else if(k==2){c=x&1;r=x>>1}else{c=x&1;r=x>>1|(p&1)<<7}
 p=p&254|c;nz(r);return r}
function ea(m){let a,b;
 switch(m){
 case 0:{const q=pc;pc=pc+1&0xffff;return q}
 case 1:return fp();
 case 2:b=fp();rd(b);return(b+X)&255;   /* zp,X / zp,Y: cycle 3 is a dummy read of the unindexed zero-page address */
 case 8:b=fp();rd(b);return(b+Y)&255;
 case 3:a=rd(pc)|rd(pc+1&0xffff)<<8;pc=pc+2&0xffff;return a;
 case 4:case 5:a=rd(pc)|rd(pc+1&0xffff)<<8;pc=pc+2&0xffff;b=a+(m==4?X:Y);cr=(a^b)&0xff00?1:0;if(cr||dmy)rd(a&0xff00|b&255);return b&0xffff;
 case 6:b=fp();rd(b);b=(b+X)&255;return rd(b)|rd((b+1)&255)<<8;   /* (zp,X): same dummy read of the pointer address before X is added */
 default:b=fp();a=rd(b)|rd((b+1)&255)<<8;const c=a+Y;cr=(a^c)&0xff00?1:0;if(cr||dmy)rd(a&0xff00|c&255);return c&0xffff}}
function mc(m,rmw,st){let e=0;if(m==4||m==5||m==7)e=(rmw||st)?1:cr;return[2,3,4,4,4,4,6,5,4][m]+e+(rmw?2:0)}

const ab=()=>{const q=rd(pc)|rd(pc+1&0xffff)<<8;pc=pc+2&0xffff;return q};
/* SHA/SHX/SHY/TAS store: the CPU first does a dummy read of the not-yet-carried address, then stores val AND (high byte of the base
   address + 1). If adding the index crossed a page, that same ANDed value also replaces the high byte of the target address.
   If a DMC DMA halts the CPU on that dummy read (the cycle right before the write), the AND with (H+1) does not happen: the plain
   register value is written and used for the high byte on a page cross. */
function shx(bs,i,val,n){const e=bs+i,d0=dmaN;rd(bs&0xff00|e&255);const v=(dmaN!=d0?val:val&((bs>>8)+1))&255;wr((bs^e)&0xff00?(e&255)|v<<8:e&0xffff,v)}
let stepN=0,nmiD=0;
/* ---- Interrupt polling ----
   A real 6502 looks at its NMI/IRQ inputs on the second-to-last cycle of every instruction. atick() copies the lines into icN/icI at the
   top of each CPU cycle, so after an instruction has finished they hold what the CPU saw before its last cycle (events of the last cycle
   itself come too late). iPoll is the I flag as the poll saw it: CLI, SEI and PLP change it one instruction late, RTI at once.
   A taken branch that stays on one page polls the lines as they were after its first cycle: an interrupt that turns up in its second
   cycle is ignored, so the next instruction runs before it (taken branches that cross a page, and branches not taken, poll as usual).
   noInt: the first instruction of a handler always runs before the next interrupt is taken. */
let icN=0,icI=0,iPoll=4,noInt=0,lastOp=0;
function intClr(){icN=icI=0;noInt=0;iPoll=p&4}
/* the 7 cycle interrupt sequence. brk=1: BRK (opcode already fetched). Otherwise an NMI/IRQ takes the place of an opcode fetch.
   An NMI that shows up before the vector is fetched (checked after the PC pushes) hijacks a BRK or an IRQ; the pushed B flag stays as it was. */
function doInt(brk,isN){
 if(!brk)rd(pc);
 rd(pc);if(brk)pc=pc+1&0xffff;
 push(pc>>8);push(pc&255);
 const useN=isN||nmi;nmi=0;
 push(brk?p|48:p&~16|32);
 p|=4;
 const a=useN?0xfffa:0xfffe;
 pc=rd(a)|rd(a+1)<<8;
 noInt=1;iPoll=4;return 7}
function step(){stepN++;
 if(noInt)noInt=0;
 else{
  if(icN)return doInt(0,1);
  if(icI&&!iPoll)return doInt(0,0)}
 const iOld=p&4,cy=exec();
 iPoll=(lastOp==0x58||lastOp==0x78||lastOp==0x28)?iOld:p&4;
 return cy}
/* Implied and accumulator instructions ($0A/$2A/$4A/$6A, the register transfers, INX/INY/DEX/DEY, the flag ops, NOP and the one-byte
   unofficial NOPs) spend their second cycle on a dummy read of the byte at PC (the byte after the opcode, PC not advanced).
   The read matters when that byte sits on a register with read side effects such as $2002, $2007, $4015 or $4016. */
const IMPL=new Uint8Array(256);for(const o of[0x0a,0x2a,0x4a,0x6a,0x88,0xa8,0xc8,0xe8,0x18,0x38,0x58,0x78,0x98,0xb8,0xd8,0xf8,0x8a,0xaa,0xca,0xea,0x9a,0xba,0x1a,0x3a,0x5a,0x7a,0xda,0xfa])IMPL[o]=1;
function exec(){
 const o=fp(),c=o&3,b=o>>2&7,a=o>>5;let m,ad,r,k;lastOp=o;
 if(IMPL[o])rd(pc);
 if((o&31)==16){const f=[128,64,1,2][o>>6],tk=((p&f)!=0)==!!(o&32);let n=fp();
  if(!tk)return 2;const sN=icN,sI=icI;   /* the lines as polled after cycle 1 */
  n=n<<24>>24;const np=pc+n&0xffff;k=(np^pc)&0xff00?4:3;rd(pc);if(k==3){icN=sN;icI=sI}if(k==4)rd(pc&0xff00|np&255);pc=np&0xffff;return k}
 switch(o){
 case 0x00:return doInt(1,0);
 case 0x20:ad=fp();rd(0x100+sp);push(pc>>8);push(pc&255);pc=ad|rd(pc)<<8;return 6;
 case 0x40:rd(pc);rd(0x100+sp);p=pull()&~16|32;pc=pull()|pull()<<8;return 6;
 case 0x60:rd(pc);ad=pull()|pull()<<8;rd(ad);pc=(ad+1)&0xffff;return 6;
 case 0x08:rd(pc);push(p|48);return 3;
 case 0x28:rd(pc);rd(0x100+sp);p=pull()&~16|32;return 4;
 case 0x48:rd(pc);push(A);return 3;
 case 0x68:rd(pc);rd(0x100+sp);A=pull();nz(A);return 4;
 case 0x88:Y=Y-1&255;nz(Y);return 2;
 case 0xa8:Y=A;nz(Y);return 2;
 case 0xc8:Y=Y+1&255;nz(Y);return 2;
 case 0xe8:X=X+1&255;nz(X);return 2;
 case 0x18:p&=~1;return 2;
 case 0x38:p|=1;return 2;
 case 0x58:p&=~4;return 2;
 case 0x78:p|=4;return 2;
 case 0x98:A=Y;nz(A);return 2;
 case 0xb8:p&=~64;return 2;
 case 0xd8:p&=~8;return 2;
 case 0xf8:p|=8;return 2;
 case 0x8a:A=X;nz(A);return 2;
 case 0xaa:X=A;nz(X);return 2;
 case 0xca:X=X-1&255;nz(X);return 2;
 case 0xea:return 2;
 case 0x9a:sp=X;return 2;
 case 0xba:X=sp;nz(X);return 2;
 case 0x4c:pc=rd(pc)|rd(pc+1&0xffff)<<8;return 3;
 case 0x6c:ad=rd(pc)|rd(pc+1&0xffff)<<8;pc=rd(ad)|rd(ad&0xff00|(ad+1)&255)<<8;return 5;
 case 0x02:case 0x12:case 0x22:case 0x32:case 0x42:case 0x52:case 0x62:case 0x72:case 0x92:case 0xb2:case 0xd2:case 0xf2:pc=pc-1&0xffff;return 2;
 case 0x80:case 0x82:case 0x89:case 0xc2:case 0xe2:fp();return 2;
 case 0x9c:ad=ab();shx(ad,X,Y,5);return 5;
 case 0x9e:ad=ab();shx(ad,Y,X,5);return 5;
 case 0x9f:ad=ab();shx(ad,Y,A&X,5);return 5;
 case 0x9b:ad=ab();sp=A&X;shx(ad,Y,sp,5);return 5;
 case 0x93:k=fp();ad=rd(k)|rd((k+1)&255)<<8;shx(ad,Y,A&X,6);return 6;
 case 0xbb:ad=ab();r=rd((ad+Y)&0xffff)&sp;A=X=sp=r;nz(A);return 4+(((ad^(ad+Y))&0xff00)?1:0)}
 if(c==1){m=[6,1,0,3,7,2,5,4][b];cr=0;dmy=(a==4||(c>1&&a!=5))?1:0;ad=ea(m);
  if(a==4){wr(ad,A);return mc(m,0,1)}
  r=rd(ad);
  switch(a){case 0:A|=r;nz(A);break;case 1:A&=r;nz(A);break;case 2:A^=r;nz(A);break;
   case 3:adc(r);break;case 5:A=r;nz(A);break;case 6:cmp(A,r);break;case 7:adc(r^255)}
  return mc(m,0,0)}
 if(c==2){
  if(b==2&&a<4){A=sh(a,A);return 2}
  m=[0,1,-1,3,-1,(a==4||a==5)?8:2,-1,a==5?5:4][b];if(m<0)return 2;
  cr=0;dmy=(a==4||(c>1&&a!=5))?1:0;ad=ea(m);
  if(a==4){wr(ad,X);return mc(m,0,1)}
  r=rd(ad);
  if(a==5){X=r;nz(X);return mc(m,0,0)}
  wr(ad,r);if(a<4)k=sh(a,r);else{k=(r+(a==6?-1:1))&255;nz(k)}
  wr(ad,k);return mc(m,1,0)}
 if(c==0){
  m=[0,1,-1,3,-1,2,-1,4][b];if(m<0)return 2;
  cr=0;dmy=(a==4||(c>1&&a!=5))?1:0;ad=ea(m);
  if(a==4){wr(ad,Y);return mc(m,0,1)}
  r=rd(ad);
  if(a==1){if(b==1||b==3)p=p&0x3d|(r&0xc0)|((A&r)?0:2)}else if(a==5){Y=r;nz(Y)}else if(a>5&&b<4)cmp(a==6?Y:X,r);
  return mc(m,0,0)}
 if(c==3){
  if(b==2){r=fp();
   switch(a){
    case 0:case 1:A&=r;nz(A);p=p&~1|A>>7;break;
    case 2:A&=r;p=p&~1|A&1;A>>=1;nz(A);break;
    case 3:A&=r;A=A>>1|(p&1)<<7;nz(A);p=p&~0x41|(A>>6&1)|(((A>>6^A>>5)&1)<<6);break;
    case 4:A=(A|0xee)&X&r;nz(A);break;
    case 5:A=X=(A|0xee)&r;nz(A);break;
    case 6:k=(A&X)-r;p=p&~1|((A&X)>=r?1:0);X=k&255;nz(X);break;
    case 7:adc(r^255)}
   return 2}
  m=[6,1,-1,3,7,(a==4||a==5)?8:2,5,(a==4||a==5)?5:4][b];
  cr=0;dmy=(a==4||(c>1&&a!=5))?1:0;ad=ea(m);
  if(a==4){wr(ad,A&X);return mc(m,0,1)}
  r=rd(ad);
  if(a==5){A=X=r;nz(A);return mc(m,0,0)}
  wr(ad,r);
  switch(a){
   case 0:k=sh(0,r);wr(ad,k);A|=k;nz(A);break;
   case 1:k=sh(1,r);wr(ad,k);A&=k;nz(A);break;
   case 2:k=sh(2,r);wr(ad,k);A^=k;nz(A);break;
   case 3:k=sh(3,r);wr(ad,k);adc(k);break;
   case 6:k=r-1&255;wr(ad,k);cmp(A,k);break;
   case 7:k=r+1&255;wr(ad,k);adc(k^255)}
  return mc(m,1,0)}
 return 2}

/* ---- APU: sample synthesis + MIDI view of the same state ---- */
const LEN=[10,254,20,2,40,4,80,6,160,8,60,10,14,12,26,14,12,16,24,18,48,20,96,22,192,24,72,26,16,28,32,30];
const MCH=[0,1,2,9],PROG=[80,80,38],DUTY=[64,96,120,159];
const NPN=[4,8,16,32,64,96,128,160,202,254,380,508,762,1016,2034,4068],DRN=[428,380,340,320,286,254,226,214,190,160,142,128,106,84,72,54],
 NPP=[4,8,14,30,60,88,118,148,188,236,354,472,708,944,1890,3778],DRP=[398,354,316,298,276,236,210,198,176,148,132,118,98,78,66,50];
/* Region timing. NTSC: 262 lines, 341/3 CPU cycles per line, 1.789773 MHz. PAL: 312 lines, 341/3.2 CPU cycles per line, 1.662607 MHz. */
let NP=NPN,DR=DRN,reg=0,SL=262,CPL=341/3,DOT=3,EDT=86,FT=16.64,cpuHz=1789773,F0=7457,F1=14913,F2=22371,F3=29829,F4=37281;
/* Bitcrush: samples are held for a while (a lower sample rate) and rounded to fewer levels. The APU path crushes the samples it makes;
   the MIDI synths play into one shared bus (getBus) that is sent through a crusher node while a bitcrushed option is chosen. */
const CR_BITS=5,CR_RATE=11025;
function mkCrush(){let ratio=4,bits=CR_BITS,acc=0,hold=0;
 const one=x=>{acc+=1;if(acc>=ratio){acc-=ratio;const L=1<<(bits-1);hold=Math.round(x*L)/L}return hold};
 return{set(r,b){ratio=Math.max(1,r);bits=b},one,run(i,o){for(let k=0;k<o.length;k++)o[k]=one(i[k]||0)}}}
const CSRC='const C=('+mkCrush+')();C.set(sampleRate/'+CR_RATE+','+CR_BITS+');registerProcessor("crush",class extends AudioWorkletProcessor{process(i,o){const a=i[0]&&i[0][0];if(a)C.run(a,o[0][0]);else o[0][0].fill(0);return true}});';
let crush=false,mbus=null,cn=null,cnTry=0;const apuC=mkCrush();
function setBus(){if(!ac||!mbus)return;try{mbus.disconnect()}catch(e){}mbus.connect(crush&&cn?cn:ac.destination)}
function getBus(){if(!mbus){mbus=ac.createGain();setBus()}return mbus}
function startCrush(){if(!ac||cn||cnTry)return;cnTry=1;
 const sp=()=>{try{const n=ac.createScriptProcessor(512,1,1),c=mkCrush();c.set(ac.sampleRate/CR_RATE,CR_BITS);n.onaudioprocess=e=>c.run(e.inputBuffer.getChannelData(0),e.outputBuffer.getChannelData(0));n.connect(ac.destination);cn=n;setBus()}catch(e){}};
 try{if(!ac.audioWorklet)return sp();
  const u=URL.createObjectURL(new Blob([CSRC],{type:'text/javascript'}));
  ac.audioWorklet.addModule(u).then(()=>{cn=new AudioWorkletNode(ac,'crush',{numberOfInputs:1,numberOfOutputs:1,outputChannelCount:[1]});cn.connect(ac.destination);setBus();URL.revokeObjectURL(u)}).catch(sp)}
 catch(e){sp()}}
let ch=[],out='apu',ma=null,ac=null,gs=[],nb=null,po=null,wn=null,ardr=null,ar=0,cps=40.58,ob=new Float32Array(4096),oi=0;
let P,T,N,D,fc,fm,odd,ph,sm,sn,smF=0,fLp=0,fIrq=0,fInh=0,fDly=0,fNew=0,fAck=0,fClr=0;   /* fClr: a $4015 read has asked for the frame IRQ flag to be cleared on the next APU get cycle. fDly/fNew: a $4017 write takes effect (frame counter reset, mode change) 3-4 CPU cycles after the write */
function apuInit(){
 cyc=dmcReq=dmcDly=0;
 const e=()=>({en:0,len:0,halt:0,cst:0,vol:0,env:0,ediv:0,estart:0,tm:0,tp:0,trig:0});
 P=[0,1].map(i=>({...e(),duty:0,seq:0,sw:0,sp:0,sn:0,ss:0,sd:0,sr:0,i}));
 T={...e(),ctrl:0,lr:0,lin:0,lrel:0,seq:0};
 N={...e(),sh:1,mode:0,per:NP[0],pi:0};
 D={en:0,loop:0,rate:DR[0],ri:0,tm:0,out:0,addr:0xc000,len:1,ca:0xc000,cl:0,buf:-1,shift:0,bits:8,sil:1,ie:0,irq:0};
 fc=fm=odd=ph=sm=sn=0;fIrq=fInh=0;fDly=fNew=0;fAck=0;fClr=0;
 ch=[P[0],P[1],T,N];for(const c of ch){c.cur=-1;c.curB=8192;c.curE=-1}}
let swOn=true;try{swOn=localStorage.getItem('flipnes:sweep')!='0'}catch(e){}   /* "Pulse sweep registers" option in Audio settings; off ignores the sweep units of both pulse channels */
const swT=c=>{if(!swOn)return c.tp;const d=c.tp>>c.ss;return c.sn?c.tp-d-(c.i?0:1):c.tp+d};
function apuW(a,d){
 if(a==0x4015){P[0].en=d&1;P[1].en=d>>1&1;T.en=d>>2&1;N.en=d>>3&1;for(const c of ch)if(!c.en)c.len=0;D.irq=0;D.en=d>>4&1;if(!D.en)D.disAt=cyc+4;else{D.disAt=0;D.dsb=0;if(!D.cl){D.ca=D.addr;D.cl=D.len;dmcDly=(cyc&1)?4:3}}return}   /* a sample restarted into an empty buffer asks for its DMA 2-3 cycles after the write */
 if(a==0x4017){fNew=d>>7;fInh=d>>6&1;if(fInh){fIrq=0;fClr=0}fDly=(cyc&1)?4:3;return}   /* the inhibit bit acts at once; the reset and mode change come 3 or 4 cycles later, depending on the CPU cycle's parity */
 const i=(a-0x4000)>>2,r=a&3;
 if(i==4){if(r==0){D.loop=d>>6&1;D.ie=d>>7&1;if(!D.ie)D.irq=0;D.ri=d&15;D.rate=DR[D.ri]}else if(r==1)D.out=d&127;else if(r==2)D.addr=0xc000+d*64;else D.len=d*16+1;return}
 const c=ch[i];
 if(r==0){if(i==2){c.ctrl=d>>7;c.halt=c.ctrl;c.lr=d&127}else{c.halt=d>>5&1;c.cst=d>>4&1;c.vol=d&15;if(i<2)c.duty=d>>6}}
 else if(r==1){if(i<2){c.sw=d>>7;c.sp=d>>4&7;c.sn=d>>3&1;c.ss=d&7;c.sr=1}}
 else if(r==2){if(i==3){c.mode=d>>7;c.pi=d&15;c.per=NP[c.pi]}else c.tp=c.tp&0x700|d}
 else{if(i!=3)c.tp=c.tp&255|(d&7)<<8;if(c.en)c.len=LEN[d>>3];c.estart=1;if(i==2)c.lrel=1;if(i<2)c.seq=0;c.trig=1}}
function qf(){
 for(const c of [P[0],P[1],N]){if(c.estart){c.estart=0;c.env=15;c.ediv=c.vol}else if(c.ediv==0){c.ediv=c.vol;if(c.env>0)c.env--;else if(c.halt)c.env=15}else c.ediv--}
 if(T.lrel)T.lin=T.lr;else if(T.lin>0)T.lin--;if(!T.ctrl)T.lrel=0}
function hf(){
 for(const c of ch)if(!c.halt&&c.len>0)c.len--;
 for(const c of P){const t=swT(c);if(swOn&&c.sd==0&&c.sw&&c.ss&&c.tp>=8&&t<=0x7ff)c.tp=t;if(c.sd==0||c.sr){c.sd=c.sp;c.sr=0}else c.sd--}}
function dstep(){
 if(!D.sil){if(D.shift&1){if(D.out<126)D.out+=2}else if(D.out>1)D.out-=2;D.shift>>=1}
 if(--D.bits==0){D.bits=8;if(D.buf>=0){D.shift=D.buf;D.buf=-1;D.sil=0}else D.sil=1}
}
const dov=[-1,-1,-1,-1],effD=c=>dov[c.i]<0?c.duty:dov[c.i];
const pv=c=>c.len&&(DUTY[effD(c)]>>(7-c.seq)&1)&&c.tp>=8&&swT(c)<=0x7ff?(c.cst?c.vol:c.env):0;
let pdot=0,vSetD=0,vClrD=0,nSet=0,nOc=0,sfD=0;   /* pdot: PPU dot of the frame at this CPU cycle (re-synced at every scanline by frame()); vSetD/vClrD: vblank set/clear already done this frame */
function atick(){
 icN=nmi;icI=(irq||(fIrq||fAck)&&!fInh||D.irq)?1:0;fAck=0;
 if(fClr&&((cyc+1)&1)){fClr=0;fIrq=0}   /* the $4015 read's clear lands as the APU enters a get cycle: at once after a put-cycle read, one cycle later after a get-cycle read */
 pdot+=DOT;
 if(tas&&tas.hi>=0&&tas.armed&&pdot>=tas.hAt)tasHalf();
 if(mmcAt>=0&&pdot>=mmcAt){mmcAt=-1;if(mask&24)mmcClk()}
 if(bySpr){if(pdot>=evNext){oaEv=oa;evNext+=341}
 if(pdot>=rstNext){rstNext+=341;if(rendNow())oa=0}}   /* rendering sets the OAM address back to 0 at dot 257 of every line */
 if(!nSet&&pdot>=82182){nSet=1;nOc=1;if(ctrl&128)nmi=1}   /* the NMI line drops one dot before the flag can be read as set (nOc: "NMI occurred", what enabling NMI through $2000 looks at) */
 if(hit>=0&&pdot>=hit+1){s0=1;hit=-1}   /* sprite 0 hit: set on the dot its pixel is drawn */
 if(!vSetD&&pdot>=82183){vSetD=1;vbl=1}   /* vblank starts at dot 1 of scanline 241; the CPU samples at the last dot of its cycle */
 if(!sfD&&pdot>=(SL-1)*341+.5){sfD=1;s0=0;ovf=0}   /* sprite 0 hit and overflow clear one dot before vblank does */
 if(nOc&&pdot>=(SL-1)*341+1)nOc=0   /* the NMI line follows the flag, one dot ahead of when a read sees it clear */
 if(!vClrD&&pdot>=(SL-1)*341+2){vClrD=1;vbl=0;nOc=0}
 cyc++;
 if(mapper==20)faClock();
 if(epOn){epAc+=epR;while(epAc>=1){epAc--;epM+=epGen();epN++}}
 if(fDly&&--fDly==0){fm=fNew;fc=0;if(fm){qf();hf()}}else fc++;
 if(fc==F0||fc==F2)qf();
 else if(fc==F1){qf();hf()}
 else if(fc==F3&&!fm){qf();hf();fIrq=1}   /* with the inhibit bit set the flag is still raised on cycles 29828 and 29829; only the IRQ line stays quiet */
 else if(fc==F4&&fm){qf();hf()}
 else if(fc==(fm?F4:F3)+1){if(!fm)fIrq=fInh?0:1;fc=0}   /* the sequence is one cycle longer than its last step (29830 and 37282 CPU cycles); the frame IRQ flag is set on the three cycles 29828-29830 */
 else if(fc==F3-1&&!fm)fIrq=1
 odd^=1;
 if(odd)for(let i=0;i<2;i++){const c=P[i];if(c.tm==0){c.tm=c.tp;c.seq=c.seq+1&7}else c.tm--}
 if(mapper==5)m5clk();
 if(T.tm==0){T.tm=T.tp;if(T.len>0&&T.lin>0)T.seq=T.seq+1&31}else T.tm--;
 if(N.tm==0){N.tm=N.per;N.sh=N.sh>>1|((N.sh&1)^(N.sh>>((dov[3]<0?N.mode:dov[3])?6:1)&1))<<14}else N.tm--;
 if(!(cyc&1)){if(D.tm==0){D.tm=(D.rate>>1)-1;dstep()}else D.tm--}   /* the DMC timer runs at the APU rate (every 2nd CPU cycle), so its DMA requests always land on the same cycle parity */
 if(D.disAt&&cyc>=D.disAt){D.disAt=0;D.dsb=1;if(!dmaOn)D.cl=0}
 if(dmcDly>0)dmcDly--;if(!dmcDly&&!dmcReq&&D.buf<0&&D.cl>0&&!D.dsb)dmcReq=1;
 const pp=pv(P[0])+pv(P[1])+(mapper==5?m5v():0),tn=dov[2]>=0?((T.len>0&&T.lin>0&&T.tp>=2&&(DUTY[dov[2]]>>(7-(T.seq>>2))&1))?15:0):T.tp<2?7:(T.seq<16?15-T.seq:T.seq-16),nz=N.len&&!(N.sh&1)?(N.cst?N.vol:N.env):0;
 const x=tn/8227+nz/12241+D.out/22638+(mapper==5?m5pcm/22638:0);
 sm+=(pp?95.88/(8128/pp+100):0)+(x?159.79/(1/x+100):0);smF+=fsa.fo;sn++;
 if(++ph>=cps){ph-=cps;if(ar&&out=='apu'&&!ffw){fLp+=(smF/sn-fLp)*.23;let sv=(sm/sn+fLp+(epOn?(eLast=epN?epM/epN:eLast):0))*.8;if(epOn){const q=Math.abs(sv);if(q>.75)sv=(sv<0?-1:1)*(.75+.25*Math.tanh((q-.75)/.25))}ob[oi++]=crush?apuC.one(sv):sv;if(oi==4096)aflush()}sm=sn=smF=0;epM=epN=0}}
/* ---- EPSM: Expansion Port Sound Module (Yamaha YMF288 / OPN3-L, 8 MHz) ----
   Six 4-operator FM channels, three SSG (AY-style) channels and a rhythm unit. Registers are reached two ways: $401C-$401F
   (reg A1=0, data A1=0, reg A1=1, data A1=1) or the universal $4016 method, where OUT1 rising latches A0, A1 and the top four data bits
   and OUT1 falling supplies the low four bits and triggers the write. The chip makes one sample every 144 master clocks (55.5 kHz);
   the CPU-clock loop in atick() runs it and averages its samples down to the output rate.
   FM follows the usual OPN design: 10-bit attenuation envelope (attack/decay/sustain/release, rates from the OPN increment table, run at fs/3),
   detune/multiple, key scale, feedback, the eight algorithms, LFO vibrato/tremolo and the independent-frequency mode of channel 3.
   Not emulated: SSG-type envelopes, timers/IRQ/status reads (the NES cannot see them), and the sample ROM of the rhythm unit,
   which is replaced by synthesized drums with the same register behaviour. */
const EP_FS=8e6/144,
 EP_DT=[[0,0,1,2],[0,0,1,2],[0,0,1,2],[0,0,1,2],[0,1,2,2],[0,1,2,3],[0,1,2,3],[0,1,2,3],[0,1,2,4],[0,1,3,4],[0,1,3,4],[0,1,3,5],[0,2,4,5],[0,2,4,6],[0,2,4,6],[0,2,5,7],
  [0,2,5,8],[0,3,6,8],[0,3,6,9],[0,3,7,10],[0,4,8,11],[0,4,8,12],[0,4,9,13],[0,5,10,14],[0,5,11,16],[0,6,12,17],[0,6,13,19],[0,7,14,20],[0,8,16,22],[0,8,16,22],[0,8,16,22],[0,8,16,22]],
 EP_LFO=[3.98,5.56,6.02,6.37,6.88,9.63,48.1,72.2],EP_PMC=[0,3.4,6.7,10,14,20,40,80],EP_AMD=[0,15,63,126],
 EP_SIN=new Float64Array(4096).map((_,i)=>Math.sin(i*Math.PI/2048)),
 EP_ATT=new Float64Array(1024).map((_,i)=>i>=1023?0:Math.pow(10,-i*.09375/20)),
 EP_FB=[0,1/64,1/32,1/16,1/8,1/4,1/2,1],   /* feedback: (previous two outputs) scaled to cycles of phase */
 EP_SL=[0,32,64,96,128,160,192,224,256,288,320,352,384,416,448,992],
 EP_SSGV=Array.from({length:16},(_,v)=>v?Math.pow(2,(v-15)/2):0),
 EP_OPI=[0,2,1,3],   /* register slot order (op1, op3, op2, op4) -> operator number */
 EP_EGI=(()=>{const t=[[0,1,0,1,0,1,0,1],[0,1,0,1,1,1,0,1],[0,1,1,1,0,1,1,1],[0,1,1,1,1,1,1,1],[1,1,1,1,1,1,1,1],[1,1,1,2,1,1,1,2],[1,2,1,2,1,2,1,2],[1,2,2,2,1,2,2,2],
  [2,2,2,2,2,2,2,2],[2,2,2,4,2,2,2,4],[2,4,2,4,2,4,2,4],[2,4,4,4,2,4,4,4],[4,4,4,4,4,4,4,4],[4,4,4,8,4,4,4,8],[4,8,4,8,4,8,4,8],[4,8,8,8,4,8,8,8],[8,8,8,8,8,8,8,8]];
  return Int32Array.from(t.flat())})();
const EP_SH=Int32Array.from({length:64},(_,r)=>r<48?11-(r>>2):0),EP_RW=Int32Array.from({length:64},(_,r)=>(r<48?r&3:Math.min(16,4*((r>>2)-11)+(r&3)))*8);
let ep=null,epMode=0,epHdr=0,epSeen=0,epOn=0,epR=EP_FS/1789773,epVol=1,epAc=0,epM=0,epN=0,eLast=0;
try{epMode=Math.min(2,Math.max(0,+localStorage.getItem('flipnes:epsm')|0));const v=+localStorage.getItem('flipnes:epsmvol');if(v>0)epVol=v}catch(e){}
function epNew(){
 const I=n=>new Int32Array(n),F=n=>new Float64Array(n);
 return{r:new Uint8Array(512),ad:0,o1:0,uh:0,ua:0,fh:0,fh3:0,lp:0,lfoOn:0,lfoInc:EP_LFO[0]/EP_FS,am:0,pm:0,e3:0,ec:0,ch3:0,
  dt:I(24),mul:I(24),tl:I(24),ks:I(24),ar:I(24),am_:I(24),d1:I(24),d2:I(24),sl:I(24),rr:I(24),
  ph:I(24),env:I(24).fill(1023),st:I(24).fill(3),key:I(24),inc:I(24),rks:I(24),
  fn:I(6),blk:I(6),fn3:I(3),blk3:I(3),fb:I(6),alg:I(6),lr:I(6).fill(3),ams:I(6),pms:I(6),f0:F(6),f1:F(6),
  tp:I(3),tc:I(3),to:I(3),np:0,nc:0,ns:1,mix:0,vol:I(3),ep:0,ecn:0,estep:0,eshape:0,erise:0,ehold:0,elvl:0,sacc:0,
  rk:I(6),rn:I(6),rt:F(6),rseed:1,rhp:0}}
function epReset(){ep=epNew();for(let c=0;c<6;c++)epCh(c)}
function epPort(p,v){const E=ep;if(!(p&1))E.ad=v|(p>>1)<<8;else epWrite(E.ad,v)}
function epUni(d){const E=ep,b=d>>1&1;   /* $4016 universal access, see the header comment */
 if(b&&!E.o1){E.uh=d>>4;E.ua=(d>>2&1)<<1|(d>>3&1)}
 else if(!b&&E.o1)epPort(E.ua,E.uh<<4|d>>4);
 E.o1=b}
function epWrite(a,d){const E=ep,bank=a>>8,rg=a&255;d&=255;E.r[a&511]=d;
 if(!bank){
  if(rg<0x10){if(rg==0x0d){E.erise=d>>2&1;E.estep=0;E.ehold=0;E.elvl=E.erise?0:15;E.ecn=0}return}
  if(rg<0x20){if(rg==0x10){const on=!(d&128);for(let i=0;i<6;i++)if(d>>i&1){if(on){E.rk[i]=1;E.rt[i]=0;E.rn[i]=0}else E.rk[i]=0}}return}
  if(rg<0x30){
   if(rg==0x22){E.lfoOn=d>>3&1;E.lfoInc=EP_LFO[d&7]/EP_FS;if(!E.lfoOn)E.lp=0}
   else if(rg==0x27){E.ch3=d>>6&1;epCh(2)}
   else if(rg==0x28){const c=d&7;if(c==3||c>6)return;const ci=c>3?c-1:c;for(let k=0;k<4;k++)epKey(ci*4+k,d>>(4+k)&1)}
   return}}
 if(rg<0x30)return;
 const lo=rg&3,c=lo+(bank?3:0),o=c*4+EP_OPI[rg>>2&3];
 if(rg<0xa0){if(lo==3)return;
  switch(rg>>4){
   case 3:E.dt[o]=d>>4&7;E.mul[o]=d&15;epCh(c);break;
   case 4:E.tl[o]=d&127;break;
   case 5:E.ks[o]=d>>6;E.ar[o]=d&31;epCh(c);break;
   case 6:E.am_[o]=d>>7;E.d1[o]=d&31;break;
   case 7:E.d2[o]=d&31;break;
   case 8:E.sl[o]=d>>4;E.rr[o]=d&15;break}
  return}
 if(rg<0xb0){
  if(rg<0xa3){E.fn[c]=(E.fh&7)<<8|d;E.blk[c]=E.fh>>3&7;epCh(c)}
  else if(rg>=0xa4&&rg<0xa7)E.fh=d;
  else if(rg>=0xa8&&rg<0xab&&!bank){const i=rg&3;E.fn3[i]=(E.fh3&7)<<8|d;E.blk3[i]=E.fh3>>3&7;epCh(2)}
  else if(rg>=0xac&&rg<0xaf&&!bank)E.fh3=d;
  return}
 if(lo==3)return;
 if(rg<0xb4){E.fb[c]=d>>3&7;E.alg[c]=d&7}
 else if(rg<0xb7){E.lr[c]=d>>6&3;E.ams[c]=d>>4&3;E.pms[c]=d&7}}
function epCh(c){const E=ep;   /* work out the phase increment and key-scale rate of the four operators of channel c */
 for(let k=0;k<4;k++){const o=c*4+k;let fn=E.fn[c],bl=E.blk[c];
  if(c==2&&E.ch3&&k<3){const i=k==0?1:k==1?2:0;fn=E.fn3[i];bl=E.blk3[i]}
  const f11=fn>>10&1,n3=(f11&((fn>>9&1)|(fn>>8&1)|(fn>>7&1)))|(f11^1)&(fn>>9&1)&(fn>>8&1)&(fn>>7&1),kc=bl<<2|f11<<1|n3,
   dd=EP_DT[kc][E.dt[o]&3]*(E.dt[o]&4?-1:1),base=(((fn<<bl)>>1)+dd)&0x1ffff,m=E.mul[o];
  E.inc[o]=(base*(m?m*2:1))>>1;E.rks[o]=kc>>(3-E.ks[o])}}
function epKey(o,on){const E=ep;
 if(on){if(!E.key[o]){E.key[o]=1;E.ph[o]=0;E.st[o]=0;if(E.ar[o]*2+E.rks[o]>=62)E.env[o]=0}}
 else if(E.key[o]){E.key[o]=0;E.st[o]=3}}
function epEg(o){const E=ep,st=E.st[o],ec=E.ec;let env=E.env[o],rt,sh,rw;const k=E.rks[o];
 if(st==0){rt=E.ar[o]?E.ar[o]*2+k:0;
  if(rt>=62)env=0;
  else if(rt>0&&!(ec&((1<<(sh=EP_SH[rt]))-1))){env+=(~env*EP_EGI[EP_RW[rt]+(ec>>sh&7)])>>4}
  if(env<=0){env=0;E.st[o]=1}}
 else{rt=st==1?(E.d1[o]?E.d1[o]*2+k:0):st==2?(E.d2[o]?E.d2[o]*2+k:0):E.rr[o]*4+2+k;
  if(rt>63)rt=63;
  if(rt>0&&!(ec&((1<<(sh=EP_SH[rt]))-1)))env+=EP_EGI[EP_RW[rt]+(ec>>sh&7)];
  if(st==1&&env>=EP_SL[E.sl[o]])E.st[o]=2;
  if(env>=1023)env=1023}
 E.env[o]=env}
function epOp(o,mod,pmm){const E=ep;let a=E.env[o]+(E.tl[o]<<3);
 if(E.am_[o]&&E.ams[o>>2])a+=E.am*EP_AMD[E.ams[o>>2]];
 const p=E.ph[o];E.ph[o]=(p+(pmm==1?E.inc[o]:(E.inc[o]*pmm)|0))&0xfffff;
 if(a>=1023)return 0;
 return EP_SIN[Math.floor((p/1048576+mod)*4096)&4095]*EP_ATT[a|0]}
function epChan(c){const E=ep,b=c*4,pmm=E.pms[c]&&E.lfoOn?Math.pow(2,E.pm*EP_PMC[E.pms[c]]/1200):1,al=E.alg[c];
 const o1=epOp(b,(E.f0[c]+E.f1[c])*EP_FB[E.fb[c]],pmm);E.f1[c]=E.f0[c];E.f0[c]=o1;
 let o2,o3,o4,s;
 switch(al){
  case 0:o2=epOp(b+1,o1*4,pmm);o3=epOp(b+2,o2*4,pmm);s=epOp(b+3,o3*4,pmm);break;
  case 1:o2=epOp(b+1,0,pmm);o3=epOp(b+2,(o1+o2)*4,pmm);s=epOp(b+3,o3*4,pmm);break;
  case 2:o2=epOp(b+1,0,pmm);o3=epOp(b+2,o2*4,pmm);s=epOp(b+3,(o1+o3)*4,pmm);break;
  case 3:o2=epOp(b+1,o1*4,pmm);o3=epOp(b+2,0,pmm);s=epOp(b+3,(o2+o3)*4,pmm);break;
  case 4:o2=epOp(b+1,o1*4,pmm);o3=epOp(b+2,0,pmm);s=o2+epOp(b+3,o3*4,pmm);break;
  case 5:o2=epOp(b+1,o1*4,pmm);o3=epOp(b+2,o1*4,pmm);s=o2+o3+epOp(b+3,o1*4,pmm);break;
  case 6:o2=epOp(b+1,o1*4,pmm);o3=epOp(b+2,0,pmm);s=o2+o3+epOp(b+3,0,pmm);break;
  default:o2=epOp(b+1,0,pmm);o3=epOp(b+2,0,pmm);s=o1+o2+o3+epOp(b+3,0,pmm)}
 return E.lr[c]?s:0}
function epSsg(){const E=ep,r=E.r;let acc=0,n=0;   /* about 4.5 ticks of the 250 kHz SSG clock per chip sample, averaged */
 E.sacc+=250000/EP_FS;
 while(E.sacc>=1){E.sacc-=1;n++;
  for(let i=0;i<3;i++){const p=(r[i*2]|(r[i*2+1]&15)<<8)||1;if(++E.tc[i]>=p){E.tc[i]=0;E.to[i]^=1}}
  if(++E.nc>=((r[6]&31)||1)*2){E.nc=0;E.ns=(E.ns>>1)|((E.ns^E.ns>>3)&1)<<16}
  if(++E.ecn>=((r[0x0b]|r[0x0c]<<8)||1)){E.ecn=0;
   if(!E.ehold){if(++E.estep>15){const sh=r[0x0d],end=E.erise?15:0;
     if(!(sh&8)){E.ehold=1;E.elvl=0}
     else if(sh&1){E.ehold=1;E.elvl=sh&2?15-end:end}
     else{if(sh&2)E.erise^=1;E.estep=0;E.elvl=E.erise?0:15}}
    else E.elvl=E.erise?E.estep:15-E.estep}}
  const m=r[7];
  for(let i=0;i<3;i++){const v=r[8+i],a=v&16?E.elvl:v&15,t=E.to[i]|(m>>i&1),z=(E.ns&1)|(m>>(i+3)&1);acc+=(t&z)?EP_SSGV[a]:0}}
 return n?acc/n:0}
function epRhythm(){const E=ep,T=1/EP_FS;let s=0;
 if(E.rk[0]|E.rk[1]|E.rk[2]|E.rk[3]|E.rk[4]|E.rk[5]){
  const m=Math.pow(10,-((E.r[0x11]&63)*.75)/20);
  E.rseed=(E.rseed*1664525+1013904223)>>>0;const w=(E.rseed>>>8)/8388608-1,hp=w-E.rhp;E.rhp=w;   /* white noise and a crude high-passed copy */
  for(let i=0;i<6;i++){if(!E.rk[i])continue;const t=E.rt[i]++*T,lv=E.r[0x18+i],g=m*Math.pow(10,-((lv&31)*1.5)/20)*((lv>>6&3)?1:0);let v=0;
   switch(i){
    case 0:v=Math.sin(2*Math.PI*(45*t+3*(1-Math.exp(-t*30))))*Math.exp(-t*14)*1.1;break;
    case 1:v=(w*.8*Math.exp(-t*22)+Math.sin(2*Math.PI*190*t)*.5*Math.exp(-t*30));break;
    case 2:v=(hp*.7+(Math.sin(2*Math.PI*3100*t)>0?.15:-.15)+(Math.sin(2*Math.PI*4700*t)>0?.1:-.1))*Math.exp(-t*5.5);break;
    case 3:v=hp*.8*Math.exp(-t*38);break;
    case 4:v=Math.sin(2*Math.PI*(110*t+3.3*(1-Math.exp(-t*18))))*Math.exp(-t*11);break;
    default:v=(hp*.5+Math.sin(2*Math.PI*1750*t)*.6)*Math.exp(-t*110)}
   if(t>1.5)E.rk[i]=0;s+=v*g}}
 return s}
function epGen(){const E=ep;
 if(E.lfoOn){E.lp+=E.lfoInc;if(E.lp>=1)E.lp-=1;const t=E.lp<.5?E.lp*2:2-E.lp*2;E.am=t;E.pm=t*2-1}else E.am=E.pm=0;
 if(++E.e3>=3){E.e3=0;E.ec=E.ec+1&0xffffff;for(let o=0;o<24;o++)epEg(o)}
 let s=0;for(let c=0;c<6;c++)s+=epChan(c);
 return(s*.2+epSsg()*.1+epRhythm()*.3)*epVol}
function epSnap(){const E=ep,n={},a={};for(const k in E){const v=E[k];if(ArrayBuffer.isView(v))a[k]=Array.from(v);else n[k]=v}return{n,a,on:epOn,seen:epSeen}}
function epLoad(z){const E=epNew();if(z&&z.n&&z.a){for(const k in z.n)if(k in E&&typeof E[k]=='number')E[k]=+z.n[k]||0;for(const k in z.a)if(E[k]&&ArrayBuffer.isView(E[k])&&z.a[k].length==E[k].length)E[k].set(z.a[k])}
 ep=E;epSeen=z&&z.seen?1:0;epUpd();eLast=0}
function epUpd(){epOn=epMode==2?0:(epMode==1||epHdr||epSeen)?1:0}

/* ---- Audio output ----
   Samples made by the emulator go into a jitter buffer that is read on the audio side. On browsers with AudioWorklet
   the reader runs on the audio thread, so a slow frame on a phone no longer starves it. Otherwise a ScriptProcessor
   is used as a fallback. The reader refills before restarting after an underrun, fades instead of clicking,
   and nudges its read speed (max 0.5%) to hold a steady amount of buffered audio instead of dropping samples. */
function mkReader(T){
 const K=32767,B=new Float32Array(32768);let wc=0,rp=0,on=0,last=0,af=T,u=0;
 return{
  push(a){for(let i=0;i<a.length;i++)B[wc++&K]=a[i];if(wc-rp>T*4)rp=wc-T},
  clear(){rp=wc;on=0;af=T},
  setT(n){T=n;af=Math.min(af,wc-rp)},
  stat(){return[u,wc-rp]},
  pull(o){
   if(!on&&wc-rp>=T){on=1;af=T}
   let rate=1;
   if(on){af+=(wc-rp-af)*.01;const r=af/T;   /* smoothed fill: normal speed holds ~1, a slow emulation settles lower and plays slower instead of cutting out */
    rate=r>=.9?Math.max(.995,Math.min(1.005,1+(r-1)*.05)):Math.max(.5,.995*r/.9)}
   for(let i=0;i<o.length;i++){
    if(on&&wc-rp>=2){const j=Math.floor(rp),f=rp-j,a=B[j&K];last=a+(B[j+1&K]-a)*f;rp+=rate}
    else{if(on)u++;on=0;last*=.995}
    o[i]=last}}}}
const WSRC='const R=('+mkReader+')(Math.round(sampleRate*.05));let n=0;registerProcessor("nes",class extends AudioWorkletProcessor{constructor(){super();this.port.onmessage=e=>{const d=e.data;d===0?R.clear():d.t?R.setT(d.t):R.push(d)}}process(i,o){R.pull(o[0][0]);if(++n>=200){n=0;this.port.postMessage(R.stat())}return true}});';
function aflush(){if(!oi)return;
 if(wn){const c=ob.slice(0,oi);wn.port.postMessage(c,[c.buffer])}
 else if(ardr)ardr.push(ob.subarray(0,oi));
 oi=0}
function aclr(){oi=0;if(wn)wn.port.postMessage(0);else if(ardr)ardr.clear()}
let fcnt=0,gfn=0,ast=[0,0];   /* gfn counts every emulated frame (fcnt is reset by the fps readout) and is used by the GIF recorder */
if(/adbg/.test(location.hash)){const d=document.createElement('div');   /* add #adbg to the page URL to show this readout */
 d.style.cssText='position:fixed;top:0;left:0;z-index:9999;background:#000a;color:#0f0;font:11px monospace;padding:3px;pointer-events:none;white-space:pre';document.body.appendChild(d);let l=performance.now();
 setInterval(()=>{const n=performance.now(),s=ardr?ardr.stat():ast,sr=ac?ac.sampleRate:48000;
  d.textContent='emu '+(fcnt*1000/(n-l)).toFixed(1)+' fps (60 = full speed)\naudio '+(wn?'worklet':ardr?'scriptproc':'none')+' '+(ac?ac.state+' '+sr:'')+'\nepsm '+(epOn?'on':'off')+'\nunderruns '+s[0]+'  buffer '+Math.round(s[1]/sr*1000)+'ms';fcnt=0;l=n},1000)}
let adMs=30;   /* audio delay in ms: smaller = tighter sound, larger = fewer dropouts on a slow phone */
function setAD(){const sr=ac?ac.sampleRate:48000;
 if(wn)wn.port.postMessage({t:Math.round(sr*adMs/1000)});
 else if(ardr)ardr.setT(Math.round(sr*Math.max(adMs,50)/1000))}   /* the ScriptProcessor fallback needs a bit more */
function startSP(){try{ardr=mkReader(Math.round(ac.sampleRate*Math.max(adMs,50)/1000));po=ac.createScriptProcessor(1024,0,1);
 po.onaudioprocess=e=>ardr.pull(e.outputBuffer.getChannelData(0));po.connect(ac.destination);ar=1}catch(e){}}
function startWL(){
 try{if(!ac.audioWorklet)return startSP();
  const u=URL.createObjectURL(new Blob([WSRC],{type:'text/javascript'}));
  ac.audioWorklet.addModule(u).then(()=>{wn=new AudioWorkletNode(ac,'nes',{numberOfInputs:0,numberOfOutputs:1,outputChannelCount:[1]});wn.port.onmessage=e=>{ast=e.data};setAD();
   wn.connect(ac.destination);ar=1;URL.revokeObjectURL(u)}).catch(()=>startSP())}
 catch(e){startSP()}}
/* MIDI view */
function tgt(i){const c=ch[i],v=i==2?15:c.cst?c.vol:c.env;
 let act=c.en&&c.len>0&&v>0,n=0;
 if(i==2)act=act&&c.lin>0&&c.tp>=2;else if(i<2)act=act&&c.tp>=8&&swT(c)<=0x7ff;
 if(i<3&&act){n=69+12*Math.log2(cpuHz/((i==2?32:16)*(c.tp+1))/440);if(n<12||n>120)act=false}
 return{act,n,v}}
function upd(i,t){const c=ch[i],b=Math.max(0,Math.min(16383,8192+Math.round((t.n-c.cur)*4096))),e=Math.round(t.v*127/15);
 if(b!=c.curB){c.curB=b;send([0xe0|MCH[i],b&127,b>>7])}
 if(e!=c.curE){c.curE=e;send([0xb0|MCH[i],11,e])}}
function non(i,t){const c=ch[i];c.cur=Math.round(t.n);c.curB=c.curE=-1;upd(i,t);send([0x90|MCH[i],c.cur,100])}
function noff(i){const c=ch[i];if(c.cur>=0)send([0x80|MCH[i],c.cur,0]);c.cur=-1}
function apuFrame(){
 if(out=='apu'){for(const c of ch)c.trig=0;return}
 for(let i=0;i<3;i++){const c=ch[i],d=i<2?effD(c):dov[2],p=d<0?38:[81,82,80,82][d];if(c.curD!==d){c.curD=d;send([0xc0|MCH[i],p])}}
 for(let i=0;i<4;i++){const c=ch[i];if(!c.trig)continue;c.trig=0;const t=tgt(i);
  if(i==3){const sh=dov[3]<0?c.mode:dov[3];if(t.act)send([0x99,sh?(c.per>=762?41:c.per>=128?40:46):(c.per>=762?36:c.per>=128?38:42),Math.max(1,Math.round(t.v*127/15))])}
  else{noff(i);if(t.act)non(i,t)}}
 for(let i=0;i<3;i++){const c=ch[i],t=tgt(i);
  if(!t.act){noff(i);continue}
  if(c.cur<0)non(i,t);else if(Math.abs(t.n-c.cur)>=.75){noff(i);non(i,t)}else upd(i,t)}}
function send(m){if(out=='syn')synth(m);else if(out=='syn2')synth2(m);else if(out!='off'&&out!='apu'){const d=ma&&ma.outputs.get(out);if(d)d.send(m)}}
function panic(){for(const m of MCH)send([0xb0|m,123,0]);for(const c of ch)c.cur=-1}
function midiInit(){PROG.forEach((p,i)=>send([0xc0|i,p]));for(const c of ch)c.curD=-1}
function setRegion(r){
 reg=r?1:0;const p=reg==1;
 SL=p?312:262;CPL=p?341/3.2:341/3;DOT=p?3.2:3;EDT=p?81:86;FT=p?19.997:16.64;cpuHz=p?1662607:1789773;epR=EP_FS/cpuHz;
 [F0,F1,F2,F3,F4]=p?[8313,16627,24939,33253,41565]:[7457,14913,22371,29829,37281];
 NP=p?NPP:NPN;DR=p?DRP:DRN;
 if(N){N.per=NP[N.pi|0];D.rate=DR[D.ri|0]}
 if(ac)cps=cpuHz/ac.sampleRate;
 $('#rg').value=reg;aclr()}
function wake(){
 if(!ac){try{
  try{if(navigator.audioSession)navigator.audioSession.type='playback'}catch(e){}   /* iOS: play even with the silent switch on */
  ac=new(window.AudioContext||window.webkitAudioContext)({latencyHint:'interactive'});nb=ac.createBuffer(1,ac.sampleRate,ac.sampleRate);
  const a=nb.getChannelData(0);for(let i=0;i<a.length;i++)a[i]=Math.random()*2-1;
  cps=cpuHz/ac.sampleRate;apuC.set(ac.sampleRate/CR_RATE,CR_BITS);startWL();if(crush)startCrush();
  ac.onstatechange=()=>{if(ac.state=='running')aclr()};
  gs=[0,1,2].map(i=>{const o=ac.createOscillator(),g=ac.createGain();o.type=i==2?'triangle':'square';g.gain.value=0;o.connect(g);g.connect(getBus());o.start();return{o,g,n:60,b:0,e:1,on:0}});
  const u=ac.createBufferSource();u.buffer=ac.createBuffer(1,1,ac.sampleRate);u.connect(ac.destination);u.start(0)}catch(e){}}   /* silent blip unlocks iOS */
 if(ac&&ac.state!='running'){try{const r=ac.resume();if(r&&r.catch)r.catch(()=>{})}catch(e){}}}   /* also covers iOS 'interrupted' */
const wv={};
function wave(d){return wv[d]||(wv[d]=(()=>{const N=64,re=new Float32Array(N+1),im=new Float32Array(N+1),k=2*Math.PI*d;
 for(let n=1;n<=N;n++){re[n]=Math.sin(n*k)/(n*Math.PI);im[n]=(1-Math.cos(n*k))/(n*Math.PI)}
 return ac.createPeriodicWave(re,im)})())}
function synth(m){if(!ac)return;const s=m[0]&0xf0,c=m[0]&15;
 if(c==9){if(s==0x90&&m[2])drum(m[1],m[2]);return}
 const g=gs[c];if(!g)return;
 if(m[0]>>4==12){const d={81:.125,82:.25,80:.5}[m[1]];if(d)g.o.setPeriodicWave(wave(d));else if(c==2)g.o.type='triangle';return}
 if(s==0x90&&m[2]){g.n=m[1];g.on=1}
 else if(s==0x80||s==0x90||(s==0xb0&&m[1]==123))g.on=0;
 else if(s==0xe0)g.b=((m[2]<<7|m[1])-8192)/4096;
 else if(s==0xb0&&m[1]==11)g.e=m[2]/127;
 g.o.frequency.setTargetAtTime(440*2**((g.n+g.b-69)/12),ac.currentTime,.004);
 g.g.gain.setTargetAtTime(g.on?g.e*.1:0,ac.currentTime,.004)}
/* Second built-in MIDI sound: a cheap General-MIDI-soundcard flavour. Pulse 1 is a detuned saw through a closing filter (synth-brass-like),
   pulse 2 a square plus triangle with a little vibrato (organ-like), the triangle channel a round bass, and the noise channel
   sounds like GM drums (kick, snare, toms, hats). Written from the idea of that sound, not copied from any particular emulator. */
let gs2=null;
function mk2(){gs2=[0,1,2].map(i=>{
 const o=ac.createOscillator(),o2=ac.createOscillator(),m2=ac.createGain(),f=ac.createBiquadFilter(),en=ac.createGain(),vg=ac.createGain();
 o.type=['sawtooth','square','triangle'][i];o2.type=['sawtooth','triangle','sine'][i];o2.detune.value=[9,0,0][i];m2.gain.value=[.7,.5,.6][i];
 f.type='lowpass';f.Q.value=[3,1,.5][i];f.frequency.value=3000;en.gain.value=0;vg.gain.value=0;
 o.connect(f);o2.connect(m2);m2.connect(f);f.connect(en);en.connect(vg);vg.connect(getBus());
 if(i<2){const lf=ac.createOscillator(),lg=ac.createGain();lf.frequency.value=5.5;lg.gain.value=i?9:5;lf.connect(lg);lg.connect(o.detune);lg.connect(o2.detune);lf.start()}
 o.start();o2.start();return{o,o2,f,en,vg,n:60,b:0,e:1,on:0}})}
function synth2(m){if(!ac)return;if(!gs2)mk2();const s=m[0]&0xf0,c=m[0]&15;
 if(c==9){if(s==0x90&&m[2])drum2(m[1],m[2]);return}
 const g=gs2[c];if(!g||s==0xc0)return;const t=ac.currentTime;
 if(s==0x90&&m[2]){g.n=m[1];g.on=1;
  const fr=440*2**((g.n+g.b-69)/12);g.o.frequency.setValueAtTime(fr,t);g.o2.frequency.setValueAtTime(c==2?fr:fr*(c==1?2:1),t);
  g.en.gain.cancelScheduledValues(t);g.f.frequency.cancelScheduledValues(t);
  if(c==2){g.f.frequency.setValueAtTime(900,t);g.en.gain.setTargetAtTime(1,t,.004)}
  else{const top=Math.min(9000,fr*(c?5:7)),rest=Math.min(5000,fr*(c?2.5:3));
   g.f.frequency.setValueAtTime(top,t);g.f.frequency.setTargetAtTime(rest,t+.01,.09);
   g.en.gain.setTargetAtTime(1,t,.004);g.en.gain.setTargetAtTime(c?.8:.7,t+.03,.15)}
  return}
 if(s==0x80||s==0x90||(s==0xb0&&m[1]==123)){if(g.on){g.on=0;g.en.gain.cancelScheduledValues(t);g.en.gain.setTargetAtTime(0,t,c==2?.02:.05)}return}
 if(s==0xe0){g.b=((m[2]<<7|m[1])-8192)/4096;if(g.on){const fr=440*2**((g.n+g.b-69)/12);g.o.frequency.setTargetAtTime(fr,t,.004);g.o2.frequency.setTargetAtTime(c==2?fr:fr*(c==1?2:1),t,.004)}return}
 if(s==0xb0&&m[1]==11){g.e=m[2]/127;g.vg.gain.setTargetAtTime(g.e*(c==2?.2:.09),t,.004)}}
function drum2(n,v){const t=ac.currentTime,a=v/127;
 const hit=(len,gn)=>{const g=ac.createGain();g.gain.setValueAtTime(gn,t);g.gain.exponentialRampToValueAtTime(.001,t+len);g.connect(getBus());return g};
 const noise=(len,type,fq,gn)=>{const b=ac.createBufferSource(),f=ac.createBiquadFilter(),g=hit(len,gn);b.buffer=nb;f.type=type;f.frequency.value=fq;b.connect(f);f.connect(g);b.start(t);b.stop(t+len+.02)};
 const tone=(len,f0,f1,gn)=>{const o=ac.createOscillator(),g=hit(len,gn);o.type='sine';o.frequency.setValueAtTime(f0,t);o.frequency.exponentialRampToValueAtTime(f1,t+len*.8);o.connect(g);o.start(t);o.stop(t+len+.02)};
 if(n==36)tone(.22,170,42,.55*a);
 else if(n==38||n==40){tone(.1,220,120,.25*a);noise(.17,'bandpass',2000,.35*a)}
 else if(n==41)tone(.2,130,70,.45*a);
 else if(n==42)noise(.05,'highpass',8000,.22*a);
 else noise(.3,'highpass',7000,.2*a)}
function drum(n,v){const t=ac.currentTime,b=ac.createBufferSource(),f=ac.createBiquadFilter(),g=ac.createGain();
 b.buffer=nb;f.type=n==36||n==41?'lowpass':'highpass';f.frequency.value=n==36?180:n==41?260:n==38||n==40?1500:7000;
 g.gain.setValueAtTime(v/127*.25,t);g.gain.exponentialRampToValueAtTime(.001,t+(n==42?.06:n==46?.3:.16));
 b.connect(f);f.connect(g);g.connect(getBus());b.start(t);b.stop(t+.2)}

/* Power-on state. Palette RAM as read from a real NES at power-up (the values blargg's power_up_palette test found; they hold the $3F10/14/18/1C mirrors too).
   The PPU reset flag: for about 29658 CPU cycles (33132 on PAL) after power-on or reset, writes to $2000, $2001, $2005 and $2006 are ignored.
   CPU registers at power-on: A, X and Y 0, SP $FD, P $34 (I set). Cold-boot RAM and nametable contents are not fixed on hardware, so they stay $00. */
const PWR_PAL=Uint8Array.from([9,1,0,1,0,2,2,13,8,16,8,36,0,0,4,44,9,1,52,3,0,4,0,20,8,58,0,2,0,32,44,8]);
let pRstUntil=0;const RSTC=()=>reg?33132:29658;
function reset(){
 panic();apuInit();midiInit();epSeen=0;epReset();epUpd();epAc=epM=epN=0;eLast=0;
 ram.fill(0);vram.fill(0);pram.set(PWR_PAL);oam.fill(0);sram.fill(0);pRstUntil=cyc+RSTC();   /* palette RAM starts with the values measured on a real console; the PPU reset flag blocks register writes for the first frame */
 A=X=Y=0;sp=0xfd;p=0x24;nmi=0;ctrl=mask=vbl=s0=ovf=v=t=fx=w=oa=buf=0;debt=0;nmiD=0;stall=0;pdot=0;vSetD=vClrD=nSet=nOc=sfD=0;oddF=0;deReset();intClr();
 prgB=chrB=0;R=[0,2,4,5,6,7,0,1];bsel=mlat=mcnt=mrel=men=irq=0;cpro=0;one=-1;if(mapper==1)m1reset();if(mapper==63){m63w(0x8000);m63log.length=0;m63n=m63ob=0}if(mapper==90)jyReset();if(mapper==5)m5Reset();if(mapper==20)fdsReset();pc=rd(0xfffc)|rd(0xfffd)<<8;intClr()}
function frame(){
 for(let sl=0;sl<SL;sl++){
  pdot=sl*341-debt*DOT;evNext=sl*341+65;rstNext=sl*341+257;
  if(sl==0){if(tas)tas.armed=1;vSetD=vClrD=nSet=sfD=0;snapScroll();if(chtRam.length)chtPoke();oddF^=1;ey=ex=0}
  else if(sl==241){tasTick();if(chtRam.length)chtPoke()}   /* the vblank flag and NMI are set inside atick() on the exact dot; the picture is drawn by ppuRun() */
  if(mapper==4)mmcAt=(sl<240||sl==SL-1)?sl*341+260:-1;   /* the MMC3 counter is clocked by the A12 rise of the sprite pattern fetch, around dot 260 of the line (not at its start) */
  else if(mapper==5)m5Line(sl);
  else if(mapper==90&&mask&24&&(sl<240||sl==SL-1)){if(jy.src==1)jyClkN((ctrl&16?34:0)+((ctrl&32)||(ctrl&8)?8:0));else if(jy.src==2)jyClkN(170)}
  debt+=CPL;
  while(debt>0){inS=true;tkd=dmaCy=0;const c1=step(),sd=stall;stall=0;inS=false;const c0=c1+sd;
   while(tkd<c1+dmaCy){atick();tkd++;if(dmcReq)dmcDma()}   /* cycles of the instruction that made no bus access of their own */
   if(sd){const kN=icN,kI=icI;for(let i=sd>8?1:sd;i>0;i--)oamDmaRun();icN=kN;icI=kI}   /* OAM DMA cycles: the instruction already polled before the DMA began, so an interrupt that arrives during the DMA waits for the next instruction's poll */
   const c=tkd;debt-=c;if(jyCpu)jyClkN(c);if(mapper==20)fdsTick(c)}
  ppuRun((sl+1)*341)}
 for(let i=0;i<8;i++)if(pa[i]<60&&++pa[i]>40)pb&=~(1<<i);
 apuFrame();aflush();fcnt++;gfn++;present();dbgTick()}
function repaintScreen(){if(!running)return;for(let i=0;i<61440;i++)fb[i]=pcol(pxi[i]);wOld=0;present()}

/* ---- Screen filters ----
   The renderer always draws the plain 256x240 picture into fb. present() then runs it through the chosen filter:
   stage 1 changes colours at 1x (Flipnote ink, greyscale, NTSC colour bleed...), stage 2 (optional) blows each pixel up to
   3x3 sub-pixels and shades them (scanlines, aperture grille, LCD grid). With no filter the picture goes straight to the canvas. */
const scr=$('#s'),f1=cx.createImageData(256,240),f1u=new Uint32Array(f1.data.buffer),f3=cx.createImageData(768,720),f3u=new Uint32Array(f3.data.buffer);
let filt=0;
/* Flipnote Studio looks: white paper and a few inks. Dark = more ink. The inks are picked by hue.
   Flipnote (DSi): black, red and blue. Flipnote 3D: black, red, blue, green and yellow (the six colours Flipnote Studio 3D offers).
   FN holds the settings from the "Flipnote filter settings" panel; the defaults give the same picture as before the panel existed. */
const FN_DEF={bri:0,con:0,col:48,hue:0,pat:'b4',str:100,d3:false,paper:'#ffffff',k:'#0e0e0e',r:'#ff2a2a',b:'#0a39ff',g:'#14a83a',y:'#ffd21f'};
const FN=Object.assign({},FN_DEF);
function bayerM(n){let m=[0];for(let q=1;q<n;q*=2){const w=q*2,N=new Array(w*w);for(let y=0;y<w;y++)for(let x=0;x<w;x++)N[y*w+x]=m[(y%q)*q+x%q]*4+[0,2,3,1][(y>=q?2:0)+(x>=q?1:0)];m=N}return m}
const FNP={b2:{n:2,m:bayerM(2)},b4:{n:4,m:bayerM(4)},b8:{n:8,m:bayerM(8)},chk:{n:2,m:[0,3,3,0]}};
const abgr=h=>{const n=parseInt(h.slice(1),16);return(0xFF000000|(n&255)<<16|(n>>8&255)<<8|(n>>16&255))>>>0};
function fnClean(){const num=(k,lo,hi)=>{const v=+FN[k];FN[k]=isFinite(v)?Math.min(hi,Math.max(lo,Math.round(v))):FN_DEF[k]};
 num('bri',-100,100);num('con',-100,100);num('col',0,160);num('hue',-180,180);num('str',0,100);
 if(!FNP[FN.pat])FN.pat='b4';FN.d3=!!FN.d3;
 for(const k of['paper','k','r','b','g','y'])if(!/^#[0-9a-f]{6}$/i.test(FN[k]))FN[k]=FN_DEF[k]}
try{Object.assign(FN,JSON.parse(localStorage.getItem('flipnes:flipnote')||'{}'))}catch(x){}
fnClean();
function flipnote(a,o,dither,v3){
 const K=abgr(FN.k),P=abgr(FN.paper),IR=abgr(FN.r),IB=abgr(FN.b),IG=abgr(FN.g),IY=abgr(FN.y),
  cf=Math.pow(2,FN.con/50),bo=FN.bri/200,thr=FN.col,hs=FN.hue,pt=FNP[FN.pat],n=pt.n,nn=n*n,str=FN.str/100,tt=new Float32Array(nn);
 for(let i=0;i<nn;i++)tt[i]=.5+((pt.m[i]+.5)/nn-.5)*str;
 for(let y=0;y<240;y++)for(let x=0;x<256;x++){const i=y*256+x,p=a[i],r=p&255,g=p>>8&255,b=p>>16&255,mx=Math.max(r,g,b),mn=Math.min(r,g,b),d=mx-mn;
  let ink=Math.min(1,(1-(.299*r+.587*g+.114*b)/255)*1.1),c=K;
  if(d>thr){let h=(mx==r?((g-b)/d+6)%6:mx==g?(b-r)/d+2:(r-g)/d+4)*60+hs;h=(h%360+360)%360;
   if(v3){c=(h>=300||h<28)?IR:h<75?IY:h<165?IG:IB;ink=Math.max(ink,d/mx*.8)}   /* light but strong colours (yellow, bright green) still need ink */
   else c=(h<90||h>=282)?IR:IB}
  ink=(ink-.5)*cf+.5-bo;
  o[i]=ink>(dither?tt[(y&(n-1))*n+(x&(n-1))]:.5)?c:P}}
const lum=(r,g,b)=>.299*r+.587*g+.114*b;
/* Game Boy greens, written as 0xFFBBGGRR: #0F380F, #306230, #8BAC0F, #9BBC0F */
const GBC=[0xFF0F380F,0xFF306230,0xFF0FAC8B,0xFF0FBC9B];
const ST1={
 flip:(a,o)=>flipnote(a,o,true,false),flipSolid:(a,o)=>flipnote(a,o,false,false),flip3d:(a,o)=>flipnote(a,o,FN.d3,true),
 grey:(a,o)=>{for(let i=0;i<61440;i++){const p=a[i],v=lum(p&255,p>>8&255,p>>16&255)|0;o[i]=0xFF000000|v<<16|v<<8|v}},
 sepia:(a,o)=>{for(let i=0;i<61440;i++){const p=a[i],r=p&255,g=p>>8&255,b=p>>16&255,
  R=Math.min(255,.393*r+.769*g+.189*b),G=Math.min(255,.349*r+.686*g+.168*b),B=Math.min(255,.272*r+.534*g+.131*b);o[i]=0xFF000000|(B|0)<<16|(G|0)<<8|(R|0)}},
 vb:(a,o)=>{for(let i=0;i<61440;i++){const p=a[i],L=lum(p&255,p>>8&255,p>>16&255)/255,v=Math.min(255,Math.pow(L,.8)*255*1.1)|0;o[i]=0xFF000000|v}},
 gb:(a,o)=>{for(let i=0;i<61440;i++){const p=a[i],L=lum(p&255,p>>8&255,p>>16&255)/255;o[i]=GBC[L<.2?0:L<.45?1:L<.72?2:3]}},
 ntsc:(a,o)=>ntscBlur(a,o)};
/* Composite video: brightness is blurred a little sideways, colour much more (chroma has far less bandwidth than luma). */
const nY=new Float32Array(256),nI=new Float32Array(256),nQ=new Float32Array(256),pI=new Float32Array(257),pQ=new Float32Array(257);
function ntscBlur(a,o){const cl=v=>v<0?0:v>255?255:v|0;
 for(let y=0;y<240;y++){const r0=y*256;
  for(let x=0;x<256;x++){const p=a[r0+x],r=p&255,g=p>>8&255,b=p>>16&255;
   nY[x]=.299*r+.587*g+.114*b;nI[x]=.596*r-.274*g-.322*b;nQ[x]=.211*r-.523*g+.312*b;pI[x+1]=pI[x]+nI[x];pQ[x+1]=pQ[x]+nQ[x]}
  for(let x=0;x<256;x++){const l=x>0?x-1:0,h=x<255?x+1:255,Y=nY[l]*.25+nY[x]*.5+nY[h]*.25,
   lo=x>3?x-3:0,hi=x<252?x+3:255,n=hi-lo+1,I=(pI[hi+1]-pI[lo])/n,Q=(pQ[hi+1]-pQ[lo])/n;
   o[r0+x]=0xFF000000|cl(Y-1.106*I+1.703*Q)<<16|cl(Y-.272*I-.647*Q)<<8|cl(Y+.956*I+.621*Q)}}}
/* stage 2: 9 shades (3 rows x 3 columns) per pixel, each with an R,G,B multiplier */
const MASK={near:new Float32Array(27).fill(1),
  scan:Float32Array.from([.8,1.15,.8].flatMap(m=>[m,m,m,m,m,m,m,m,m])),
  grille:Float32Array.from([.85,1.1,.85].flatMap(m=>[[1.7,.5,.5],[.5,1.7,.5],[.5,.5,1.7]].flatMap(c=>c.map(v=>v*m)))),
  lcd:Float32Array.from([0,1,2].flatMap(dy=>[0,1,2].flatMap(dx=>{const v=dy==2||dx==2?.45:1;return[v,v,v]}))),
  lcdGb:Float32Array.from([0,1,2].flatMap(dy=>[0,1,2].flatMap(dx=>{const v=dy==2||dx==2?.8:1;return[v,v,v]})))};
function expand(a,mode){const m=MASK[mode],W=768;
 for(let y=0;y<240;y++)for(let x=0;x<256;x++){const p=a[y*256+x],r=p&255,g=p>>8&255,b=p>>16&255;
  for(let dy=0;dy<3;dy++){const row=(y*3+dy)*W+x*3;
   for(let dx=0;dx<3;dx++){const k=(dy*3+dx)*3,R=r*m[k],G=g*m[k+1],B=b*m[k+2];
    f3u[row+dx]=0xFF000000|(B>255?255:B|0)<<16|(G>255?255:G|0)<<8|(R>255?255:R|0)}}}}
/* Capture card: a recording of real NES hardware over composite, as seen on video. Measured from a capture of Super Mario Bros.
   Colours come straight from the NES colour numbers through CAPPAL (what each NES colour looked like in the capture), so they do not
   depend on the Palette menu. On top: brightness softened sideways, colour smeared about 4 pixels either way (black outlines pick up a
   blue tint next to the sky), a little ringing, the backdrop colour running past the picture into the overscan on both sides, dark
   picture edges, a black blanking bar at the bottom, and the picture stretched to the capture's 1852x1080 shape. */
const CAP={L:15,R:11,B:3,OW:1852,OH:1080};
const CAPPAL="655f6b,182689,2412a5,3c04a1,51067f,5b0846,580d0c,4c200d,37330d,1e420e,184a0e,184715,193a54,0f0605,0f0605,0f0605,a19eae,3054d4,4d3bf6,6c27f4,861fc6,94247c,91352a,814d12,65660f,457a0f,2d8512,227e3d,236d90,0f0605,0f0605,0f0605,e7e7fa,739df9,887dff,ae6ff7,cc67f6,d26bc8,d17d75,c4962e,a7b010,81bf12,6ccb3e,5fc688,62b5dc,0f0605,0f0605,0f0605,ededf3,b8c9fa,c3bff9,d0b7f9,ddb3f9,deb5e6,debcc4,d9c7a7,cdd198,c0d99a,b5dcae,afdbcc,b1d3ee,aba8b8,0f0605,0f0605".split(',').map(h=>{const n=parseInt(h,16);return(0xFF000000|(n&255)<<16|(n>>8&255)<<8|n>>16)>>>0});
const capCl=v=>v<0?0:v>255?255:v|0;
const cY=new Float32Array(256),cI=new Float32Array(256),cQ=new Float32Array(256),cpI=new Float32Array(257),cpQ=new Float32Array(257);
ST1.cap=(a,o)=>{
 for(let y=0;y<240;y++){const r0=y*256;
  for(let x=0;x<256;x++){const p=CAPPAL[pxi[r0+x]&63],r=p&255,g=p>>8&255,b=p>>16&255;
   cY[x]=.299*r+.587*g+.114*b;cI[x]=.596*r-.274*g-.322*b;cQ[x]=.211*r-.523*g+.312*b;cpI[x+1]=cpI[x]+cI[x];cpQ[x+1]=cpQ[x]+cQ[x]}
  for(let x=0;x<256;x++){const l=x>0?x-1:0,h=x<255?x+1:255,l2=x>1?x-2:0,h2=x<254?x+2:255,
   Yb=cY[l]*.22+cY[x]*.56+cY[h]*.22,Y=Yb+.2*(Yb-(cY[l2]+cY[h2])*.5),
   lo=x>4?x-4:0,hi=x<251?x+4:255,n=hi-lo+1,I=(cpI[hi+1]-cpI[lo])/n,Q=(cpQ[hi+1]-cpQ[lo])/n,
   dc=((x+y)&1?.5:-.5)*.05*(I+Q);   /* faint dot crawl: a fine zigzag on coloured edges */
   o[r0+x]=0xFF000000|capCl(Y+dc-1.106*I+1.703*Q)<<16|capCl(Y+dc-.272*I-.647*Q)<<8|capCl(Y+dc+.956*I+.621*Q)}}};
let capCv=null,capCx,capImg,capU;
function presentCap(s){
 const W=CAP.L+256+CAP.R,H=240+CAP.B;
 if(!capCv){capCv=document.createElement('canvas');capCv.width=W;capCv.height=H;capCx=capCv.getContext('2d');capImg=capCx.createImageData(W,H);capU=new Uint32Array(capImg.data.buffer)}
 const bd=CAPPAL[pram[0]&63],dk=0xFF341212,dk2=0xFF96467A,bl=CAPPAL[15];   /* edge colours are 0xFFBBGGRR */
 for(let y=0;y<H;y++){const r=y*W;
  if(y>=240){capU.fill(bl,r,r+W);continue}
  capU.fill(bd,r,r+W);capU.set(s.subarray(y*256,y*256+256),r+CAP.L);
  capU[r]=dk;capU[r+1]=dk2;capU[r+W-1]=dk2;capU[r+W-2]=bd}   /* dark picture edges */
 capCx.putImageData(capImg,0,0);
 if(scr.width!=CAP.OW||scr.height!=CAP.OH){scr.width=CAP.OW;scr.height=CAP.OH}
 scr.style.imageRendering='auto';scr.style.aspectRatio=CAP.OW+'/'+CAP.OH;setAR(CAP.OW,CAP.OH);   /* the page's own 256/240 aspect ratio must be overridden or the stretch never shows */
 cx.imageSmoothingEnabled=true;cx.drawImage(capCv,0,0,CAP.OW,CAP.OH)}
const FIL=[
 ['none','None'],['flip','Flipnote (dithered)',ST1.flip],['flipSolid','Flipnote (solid)',ST1.flipSolid],['flip3d','Flipnote 3D',ST1.flip3d],
 ['scan','CRT scanlines',null,'scan'],['grille','CRT aperture grille',null,'grille'],['crt','CRT composite (colour bleed + scanlines)',ST1.ntsc,'scan'],
 ['ntsc','NTSC colour bleed',ST1.ntsc],['lcd','LCD grid',null,'lcd'],['gb','Game Boy',ST1.gb,'lcdGb'],['vb','Virtual Boy',ST1.vb],
 ['grey','Greyscale',ST1.grey],['sepia','Sepia',ST1.sepia],['soft','Soft (sharp bilinear)',null,'near',true],
 ['cap','Capture card (real NES recording)',ST1.cap,null,false,presentCap]];
/* Overscan: ovX and ovY are the pixels cropped from each side (of the 256x240 picture); the canvas is made smaller and the image drawn shifted so the edges fall outside it. */
let ovX=0,ovY=0,arKey='';
function setAR(w,h){const k=w+'/'+h;if(k!=arKey){arKey=k;document.documentElement.style.setProperty('--ar',w/h)}}
function setOut(w,h,soft){const k=w/256,cw=w-2*ovX*k,ch=h-2*ovY*k;
 if(scr.width!=cw||scr.height!=ch){scr.width=cw;scr.height=ch}scr.style.imageRendering=soft?'auto':'';
 scr.style.aspectRatio=ovX||ovY?cw+'/'+ch:'';setAR(cw,ch)}
function present(){const F=FIL[filt];
 let s=fb;if(F[2]&&(!byView||gif.on)){F[2](fb,f1u);s=f1u}   /* s: the 256x240 picture after the filter's colour stage */
 if(gif.on)gifFrame(s);
 if(byView){presentWorld();return}
 if(F[5]){F[5](s);return}
 if(!filt){setOut(256,240);cx.putImageData(img,-ovX,-ovY);return}
 if(F[3]){setOut(768,720,F[4]);expand(s,F[3]);cx.putImageData(f3,-ovX*3,-ovY*3)}
 else{setOut(256,240);cx.putImageData(s===fb?img:f1,-ovX,-ovY)}}
$('#fls').innerHTML=FIL.map((f,i)=>`<option value="${i}">${f[1]}</option>`).join('');
$('#fls').onchange=e=>{filt=+e.target.value;try{localStorage.setItem('flipnes:filter',FIL[filt][0])}catch(x){}repaintScreen();fnSync()};
try{const k=FIL.findIndex(f=>f[0]==localStorage.getItem('flipnes:filter'));if(k>0){filt=k;$('#fls').value=k}}catch(x){}
/* ---- Flipnote filter settings panel ---- */
const fnEls=[...document.querySelectorAll('#fnp [data-fn]')];
function fnSave(){try{localStorage.setItem('flipnes:flipnote',JSON.stringify(FN))}catch(x){}}
function fnShow(){for(const e of fnEls){const k=e.dataset.fn;if(e.type=='checkbox')e.checked=!!FN[k];else e.value=FN[k];
  if(e.type=='range'){const o=e.parentNode.querySelector('output'),v=FN[k];o.textContent=k=='str'?v+'%':k=='hue'?v+'\u00b0':v}}}
/* grey out the controls that do nothing for the Flipnote filter that is selected (all stay usable when another filter is chosen) */
function fnSync(){const key=FIL[filt][0],on=/^flip/.test(key);
 for(const l of document.querySelectorAll('#fnp label[data-for]')){const w=l.dataset.for;let use=true;
  if(on){if(w=='dith')use=key=='flip'||(key=='flip3d'&&FN.d3);else if(w=='f3')use=key=='flip3d'}
  l.classList.toggle('dis',!use);for(const e of l.querySelectorAll('input,select'))e.disabled=!use||gif.on&&e.type=='color'}}
for(const e of fnEls)e.addEventListener('input',()=>{const k=e.dataset.fn;FN[k]=e.type=='checkbox'?e.checked:e.type=='range'?+e.value:e.value;fnClean();fnSave();fnShow();fnSync();if(/^flip/.test(FIL[filt][0]))repaintScreen()});
$('#fnrs').onclick=()=>{Object.assign(FN,FN_DEF);fnSave();fnShow();fnSync();if(/^flip/.test(FIL[filt][0]))repaintScreen()};

/* ---- GIF recorder ----
   Records the 256x240 picture (after the colour stage of the chosen filter, so Flipnote, greyscale, Game Boy... are kept; the 3x3
   scanline/grille/LCD masks are not). Frames are taken per emulated frame, so fast-forward and pause behave. Each frame is packed
   (LZW) straight away so long recordings stay small; the palette is one global table built from the colours seen. */
const gif={on:false,N:2,bits:8,pal:[],map:new Map(),cube:false,chunks:[],bytes:0,frames:0,skip:0,last:-1,t:0,given:0,url:null,idx:new Uint8Array(61440)};
const gOut=new Uint8Array(140000),gTk=new Int32Array(1<<20),gTv=new Int16Array(1<<20);let gGen=0;
const GIF_MAX=96*1048576;
/* GIF LZW. Written after the well-known omggif encoder; returns the new write position. */
function gifLzw(ix,mb,buf,p){
 buf[p++]=mb;let sub=p++;const clr=1<<mb,mask=clr-1,eoi=clr+1;let nxt=eoi+1,sz=mb+1,sh=0,cur=0;
 const put=(c,w)=>{cur|=c<<sh;sh+=w;while(sh>=8){buf[p++]=cur&255;cur>>=8;sh-=8;if(p===sub+256){buf[sub]=255;sub=p++}}};
 gGen++;let ib=ix[0]&mask;put(clr,sz);
 for(let i=1;i<ix.length;i++){const k=ix[i]&mask,key=ib<<8|k;
  if(gTk[key]===gGen){ib=gTv[key]}
  else{put(ib,sz);
   if(nxt===4096){put(clr,sz);nxt=eoi+1;sz=mb+1;gGen++}
   else{if(nxt>=(1<<sz))sz++;gTk[key]=gGen;gTv[key]=nxt++}
   ib=k}}
 put(ib,sz);put(eoi,sz);
 while(sh>0){buf[p++]=cur&255;cur>>=8;sh-=8;if(p===sub+256){buf[sub]=255;sub=p++}}
 if(sub+1===p)buf[sub]=0;else{buf[sub]=p-sub-1;buf[p++]=0}
 return p}
function gifNear(c){const r=c&255,g=c>>8&255,b=c>>16&255;let best=0,bd=1e9;
 for(let i=0;i<gif.pal.length;i++){const q=gif.pal[i],dr=(q&255)-r,dg=(q>>8&255)-g,db=(q>>16&255)-b,d=dr*dr+dg*dg+db*db;if(d<bd){bd=d;best=i}}return best}
function gifIndex(s,ix){const G=gif;
 if(G.cube){for(let i=0;i<61440;i++){const c=s[i];ix[i]=Math.round((c&255)/51)*42+Math.round((c>>8&255)/42.5)*6+Math.round((c>>16&255)/51)}return}
 const cap=1<<G.bits,pal=G.pal,map=G.map;let lc=-1,li=0;
 for(let i=0;i<61440;i++){const c=s[i]&0xFFFFFF;
  if(c!==lc){let k=map.get(c);if(k===undefined){if(pal.length<cap){k=pal.length;pal.push(c)}else k=gifNear(c);map.set(c,k)}lc=c;li=k}
  ix[i]=li}}
function gifFrame(s){const G=gif;
 if(gfn===G.last)return;G.last=gfn;   /* only once per emulated frame (repaints while paused are skipped) */
 if(G.skip++%G.N)return;
 gifIndex(s,G.idx);
 G.t+=G.N*FT/10;let d=Math.round(G.t)-G.given;if(d<2)d=2;G.given+=d;   /* delay in 1/100 s; fractions carry over, and 1 cs is avoided (browsers play it as 10) */
 const o=gOut;let p=0;
 o[p++]=0x21;o[p++]=0xF9;o[p++]=4;o[p++]=4;o[p++]=d&255;o[p++]=d>>8;o[p++]=0;o[p++]=0;
 o.set([0x2C,0,0,0,0,0,1,240,0,0],p);p+=10;
 p=gifLzw(G.idx,G.bits,o,p);
 G.chunks.push(o.slice(0,p));G.bytes+=p;G.frames++;
 if(!(G.frames&7))gifSay();
 if(G.bytes>GIF_MAX)gifStop(true)}
function gifSay(extra){const G=gif;$('#gs').textContent=(G.on?'Recording\u2026 ':'')+G.frames+' frames, '+(G.given/100).toFixed(1)+' s, '+(G.bytes/1048576).toFixed(1)+' MB'+(extra?' \u2013 '+extra:'')}
const gifLock=on=>{$('#fls').disabled=on;$('#pls').disabled=on;$('#gfr').disabled=on;fnSync()};
function gifStart(){const G=gif;
 if(!running){$('#gs').textContent='Load a game first, then start recording.';return}
 const key=FIL[filt][0];
 G.N=+$('#gfr').value||2;G.cube=key=='ntsc'||key=='crt';
 G.bits=G.cube?8:key=='gb'?2:/^flip/.test(key)?4:8;
 G.pal=G.cube?Array.from({length:252},(_,i)=>{const r=Math.round((i/42|0)*51),g=Math.round((i/6|0)%7*42.5),b=Math.round(i%6*51);return r|g<<8|b<<16}):[];
 G.map=new Map();G.chunks=[];G.bytes=0;G.frames=0;G.skip=0;G.last=gfn;G.t=0;G.given=0;G.on=true;
 $('#gr').setAttribute('aria-pressed','true');$('#gr').textContent='Stop recording (F9)';$('#gdl').hidden=true;gifLock(true);gifSay()}
function gifStop(auto){const G=gif;if(!G.on)return;G.on=false;
 $('#gr').setAttribute('aria-pressed','false');$('#gr').textContent='Record GIF (F9)';gifLock(false);
 if(!G.frames){$('#gs').textContent='No frames were recorded (the game has to be running).';return}
 const n=1<<G.bits,head=new Uint8Array(13+n*3+19);let p=0;
 for(const ch of'GIF89a')head[p++]=ch.charCodeAt(0);
 head.set([0,1,240,0,0x80|0x70|(G.bits-1),0,0],p);p+=7;
 for(let i=0;i<n;i++){const c=G.pal[i]||0;head[p++]=c&255;head[p++]=c>>8&255;head[p++]=c>>16&255}
 head.set([0x21,0xFF,11,...'NETSCAPE2.0'.split('').map(ch=>ch.charCodeAt(0)),3,1,0,0,0],p);p+=19;
 const blob=new Blob([head,...G.chunks,new Uint8Array([0x3B])],{type:'image/gif'});
 if(G.url)URL.revokeObjectURL(G.url);G.url=URL.createObjectURL(blob);
 const a=$('#gdl');a.href=G.url;a.download=romName.replace(/\.nes$/i,'')+'_'+new Date().toISOString().slice(0,19).replace(/[-:T]/g,'').replace(/^(\d{8})(\d{6})$/,'$1_$2')+'.gif';
 a.hidden=false;a.click();
 gifSay((auto?'size limit reached, ':'')+'saved as '+a.download);G.chunks=[]}
$('#gr').onclick=()=>{if(gif.on)gifStop();else gifStart()};
fnShow();fnSync();


/* ---- Beyond the screen ----
   The PPU keeps four 32x30 nametables (a 512x480 world) but only ever shows a 256x240 window of it, found by the scroll registers.
   The Bypass button can show the rest of that world, and lift two limits real hardware has: the 8 pixel strip on the left that
   games can hide, and the 8-sprites-per-line cap (the overflow flag is still set, so games behave the same). */
let byView=0,byOut=true,byHid=false,wOld=0,wCnt=0,wsx=0,wsy=0;
const wimg=cx.createImageData(512,480),wu=new Uint32Array(wimg.data.buffer),oimg=cx.createImageData(512,480),ou=new Uint32Array(oimg.data.buffer),simg=cx.createImageData(256,272),su=new Uint32Array(simg.data.buffer);
function snapScroll(){wsx=((t&31)*8+fx+(t>>10&1)*256)%512;wsy=((t>>5&31)*8+(t>>12&7)+(t>>11&1)*240)%480}
/* every nametable as the PPU would draw it right now (background only; mid-frame tricks such as split scrolls show their end state) */
function renderWorld(){if(mapper==5)m5ms=ctrl&32?1:-1;try{renderWorld0()}finally{m5ms=-1}}
function renderWorld0(){const base=ctrl&16?0x1000:0;
 for(let n=0;n<4;n++){const ox=(n&1)*256,oy=(n>>1)*240,nb=0x2000|n<<10;
  for(let cy=0;cy<30;cy++)for(let cxx=0;cxx<32;cxx++){
   const tile=ppuRd(nb|cy<<5|cxx),at=ppuRd(nb|0x3c0|(cy>>2)<<3|cxx>>2)>>((cy&2)<<1|cxx&2)&3,pa=base+tile*16,pl=at<<2;
   for(let r=0;r<8;r++){const lo=ppuRd(pa+r),hi=ppuRd(pa+r+8),o=(oy+cy*8+r)*512+ox+cxx*8;
    for(let b=0;b<8;b++){const c=lo>>(7-b)&1|(hi>>(7-b)&1)<<1;wu[o+b]=PAL[pram[c?pl+c:0]&63]}}}}}
/* Sprites the screen cuts off: Y of 240 or more is below the last scanline (games park unused sprites there), and sprites that
   straddle the bottom edge lose their lower rows. put(x,y,colour) gets x 0-255 and y 0-31 (rows 240-271). */
function hiddenSprites(put){if(mapper==5)m5ms=ctrl&32?0:-1;try{hiddenSprites0(put)}finally{m5ms=-1}}
function hiddenSprites0(put){const h=ctrl&32?16:8;
 for(let i=63;i>=0;i--){const sy=oam[i*4]+1,tl=oam[i*4+1],at=oam[i*4+2],sx=oam[i*4+3];
  if(sy+h<=240||sy>271)continue;
  for(let r=0;r<h;r++){const yy=sy+r;if(yy<240||yy>271)continue;
   const row=at&128?h-1-r:r,pa=h==8?(ctrl&8?0x1000:0)+tl*16+row:(tl&1)*0x1000+(tl&0xfe)*16+(row&8)*2+(row&7),lo=ppuRd(pa),hi=ppuRd(pa+8);
   for(let bx=0;bx<8;bx++){const bit=at&64?bx:7-bx,c=lo>>bit&1|(hi>>bit&1)<<1;if(c&&sx+bx<256)put(sx+bx,yy-240,PAL[pram[16|(at&3)<<2|c]&63])}}}}
function presentWorld(){
 scr.style.imageRendering='';
 if(byView==3){   /* normal screen with the hidden-sprite strip underneath */
  if(scr.width!=256||scr.height!=272){scr.width=256;scr.height=272}scr.style.aspectRatio='256/272';setAR(256,272);
  su.set(fb,0);su.fill(0xFF241E1E,61440);
  hiddenSprites((x,y,c)=>{su[(240+y)*256+x]=c});
  cx.putImageData(simg,0,0);
  if(byOut){cx.lineWidth=1;cx.strokeStyle='rgba(0,220,255,.8)';cx.strokeRect(.5,240.5,255,31)}
  return}
 if(scr.width!=512||scr.height!=480){scr.width=512;scr.height=480}scr.style.aspectRatio='';setAR(512,480);
 if(!wOld||++wCnt%3==0){renderWorld();wOld=1}
 let dx,dy;
 if(byView==2){ou.set(wu);dx=wsx;dy=wsy}                     /* full map */
 else{const ex=((wsx-128)%512+512)%512,ey=((wsy-120)%480+480)%480;   /* the screen in the middle, the rest of the world dimmed around it */
  for(let y=0;y<480;y++){const sr=((ey+y)%480)*512,o=y*512;for(let x=0;x<512;x++){ou[o+x]=0xFF000000|(wu[sr+(ex+x)%512]&0xFEFEFE)>>1}}
  dx=128;dy=120}
 for(let y=0;y<240;y++){const o=((dy+y)%480)*512,s=y*256;for(let x=0;x<256;x++)ou[o+(dx+x)%512]=fb[s+x]}   /* the real picture, sprites included */
 if(byHid)hiddenSprites((x,y,c)=>{ou[((dy+240+y)%480)*512+(dx+x)%512]=c});
 cx.putImageData(oimg,0,0);
 if(byOut){cx.lineWidth=1;
  for(const ox of byView==2?[0,-512]:[0])for(const oy of byView==2?[0,-480]:[0]){
   cx.strokeStyle='rgba(255,0,255,.8)';cx.strokeRect(dx+ox+.5,dy+oy+.5,255,239);
   if(byHid){cx.strokeStyle='rgba(0,220,255,.8)';cx.strokeRect(dx+ox+.5,dy+240+oy+.5,255,31)}}}}
const B=$('#by'),BP=$('#byp'),BV=$('#byv');
function byApply(save=true){const on=B.getAttribute('aria-pressed')=='true',v=BV.value;
 B.textContent='Bypass screen limits: '+(on?'on':'off');BP.hidden=!on;
 const hid=$('#byh').getAttribute('aria-pressed')=='true';
 byL8=on&&$('#byl').checked;bySpr=on&&$('#bys').checked;byOut=$('#byo').checked;byHid=on&&hid;
 $('#byh').textContent='Hidden sprites below: '+(hid?'on':'off');
 byView=on?(v=='map'?2:v=='ext'?1:hid?3:0):0;wOld=0;
 if(save)try{localStorage.setItem('flipnes:bypass',JSON.stringify({on,v,h:hid,l:$('#byl').checked,s:$('#bys').checked,o:byOut}))}catch(x){}
 repaintScreen()}
B.onclick=()=>{B.setAttribute('aria-pressed',B.getAttribute('aria-pressed')=='true'?'false':'true');byApply()};
for(const k of['#byv','#byl','#bys','#byo'])$(k).onchange=()=>byApply();
$('#byh').onclick=e=>{e.target.setAttribute('aria-pressed',e.target.getAttribute('aria-pressed')=='true'?'false':'true');byApply()};
try{const o=JSON.parse(localStorage.getItem('flipnes:bypass')||'null');if(o){B.setAttribute('aria-pressed',o.on?'true':'false');if(['ext','map','norm'].includes(o.v))BV.value=o.v;
 $('#byh').setAttribute('aria-pressed',o.h===false?'false':'true');$('#byl').checked=!!o.l;$('#bys').checked=!!o.s;$('#byo').checked=!!o.o;byApply(false)}}catch(x){}

/* ---- Screen size ---- */
const SZ=[['fit','Fit width'],['win','Fit window'],['1','1x (256 px)'],['2','2x'],['3','3x'],['4','4x'],['c','Custom']];
let szMode='fit',szCustom=768;
$('#szs').innerHTML=SZ.map(z=>`<option value="${z[0]}">${z[1]}</option>`).join('');
function sizeApply(save){const b=document.body,r=document.documentElement.style;
 if(szMode=='fit'){b.classList.remove('sz');r.removeProperty('--sw')}
 else{const w=Math.max(128,Math.round(szMode=='win'?Math.min(innerWidth-66,(innerHeight-150)*256/240):szMode=='c'?szCustom:256*szMode));
  b.classList.add('sz');r.setProperty('--sw',w+'px')}
 $('#szs').value=szMode;$('#szr').value=Math.round(scr.clientWidth/8)*8;
 if(save)try{localStorage.setItem('flipnes:size',szMode=='c'?'c:'+szCustom:szMode)}catch(x){}}
$('#szs').onchange=e=>{szMode=e.target.value;if(szMode=='c')szCustom=Math.round(scr.clientWidth)||szCustom;sizeApply(true)};
$('#szr').oninput=e=>{szMode='c';szCustom=+e.target.value;sizeApply(true)};
$('#szr').addEventListener('keydown',e=>e.stopPropagation());
addEventListener('resize',()=>{if(szMode=='win'||szMode=='fit')sizeApply(false)});
{const st=$('#stage'),fs=st.requestFullscreen||st.webkitRequestFullscreen;
 if(fs)$('#fsb').onclick=()=>{if(document.fullscreenElement||document.webkitFullscreenElement)(document.exitFullscreen||document.webkitExitFullscreen).call(document);else fs.call(st)};
 else $('#fsb').hidden=true}
try{const z=localStorage.getItem('flipnes:size')||'fit';if(z.startsWith('c:')){szMode='c';szCustom=Math.min(1536,Math.max(128,+z.slice(2)||768))}else if(SZ.some(q=>q[0]==z))szMode=z}catch(x){}
sizeApply(false);
{const sel=$('#ovs');
 const set=(v,save)=>{v=v==1||v==2?v:0;ovX=v==2?8:0;ovY=v?8:0;sel.value=v;
  if(save)try{localStorage.setItem('flipnes:overscan',v)}catch(x){}
  if(save)repaintScreen()};
 sel.onchange=e=>set(+e.target.value,true);
 try{set(+localStorage.getItem('flipnes:overscan'),false)}catch(x){set(0,false)}}
/* ---- Save states ---- */
let romId='';
const fnv=u=>{let h=0x811c9dc5;for(let i=0;i<u.length;i++){h^=u[i];h=Math.imul(h,16777619)}return(h>>>0).toString(16)};
const b64=u=>{let s='';for(let i=0;i<u.length;i+=8192)s+=String.fromCharCode.apply(null,u.subarray(i,i+8192));return btoa(s)};
const dec=(s,n)=>{const b=atob(s);if(b.length!=n)throw Error('size');const u=new Uint8Array(n);for(let i=0;i<n;i++)u[i]=b.charCodeAt(i);return u};
const SLOTS=4,MIDIF=['cur','curB','curE','curD','trig'],held={};
const skey=n=>'flipnes:'+romId+':'+n;
function slotPut(n,txt){held[skey(n)]=txt;try{localStorage.setItem(skey(n),txt);return true}catch(e){return false}}
function slotGet(n){let txt=null;try{txt=localStorage.getItem(skey(n))}catch(e){}return txt||held[skey(n)]||null}
function refreshSlots(){
 for(let n=1;n<=SLOTS;n++){let label='empty';const txt=running?slotGet(n):null;
  if(txt){try{const d=new Date(JSON.parse(txt).at),tm=d.toLocaleTimeString([],{hour:'numeric',minute:'2-digit'});
   label=d.toDateString()==new Date().toDateString()?tm:d.toLocaleDateString([],{month:'short',day:'numeric'})+' '+tm}catch(e){label='damaged'}}
  $('#ss').options[n-1].textContent='Slot '+n+' ('+label+')'}}
function snapshot(){
 const apu=JSON.parse(JSON.stringify([P[0],P[1],T,N,D]));
 for(const o of apu.slice(0,4))for(const f of MIDIF)delete o[f];
 return JSON.stringify({fmt:1,rom:romId,mapper,reg,at:Date.now(),
  cpu:{A,X,Y,sp,pc,p,nmi,stall,bus},
  ppu:{ctrl,mask,vbl,s0,ovf,v,t,fx,w,oa,buf,pb,debt,latch,strobe,latch2},
  de:[bgLo,bgHi,atLo,atHi,latL,latH,oddF],
  map:{vert,prgB,chrB,R,bsel,mlat,mcnt,mrel,men,irq,cpro,m63l,jy:mapper==90?jy:undefined,m1:mapper==1?[m1s,m1c,m1ctl,m1c0,m1c1,m1p]:undefined,m5:mapper==5?m5Snap():undefined},
  apu:{ch:apu,fc,fm,odd,ph,sm,sn,fIrq,fInh,cp:cyc&1,dq:dmcReq,dd:dmcDly,fd:fDly,fn:fNew,pr:Math.max(0,pRstUntil-cyc)},
  pa:Array.from(pa),fds:mapper==20?fdsSnap():undefined,ep:epSnap(),
  ram:b64(ram),sram:b64(sram),vram:b64(vram),pram:b64(pram),oam:b64(oam),chr:chrRam?b64(chr):null})}
function restore(txt){
 const s=JSON.parse(txt);
 if(s.fmt!=1||s.rom!=romId||s.mapper!=mapper||!s.apu||s.apu.ch.length!=5||s.pa.length!=8)throw Error('mismatch');
 if(mapper==63&&s.map.m63l===undefined)throw Error('old');
 if(mapper==90&&!s.map.jy)throw Error('old');
 if(mapper==1&&!(Array.isArray(s.map.m1)&&s.map.m1.length==6))throw Error('old');
 if(mapper==5&&!s.map.m5)throw Error('old');
 if(mapper==20&&!s.fds)throw Error('old');
 const fz=mapper==20?fdsDecode(s.fds):null;
 if(mapper==5)dec(s.map.m5.ex,1024);
 /* decode everything first, so a damaged slot never leaves the emulator half-restored */
 const a={ram:dec(s.ram,ram.length),sram:dec(s.sram,sram.length),vram:dec(s.vram,vram.length),pram:dec(s.pram,pram.length),oam:dec(s.oam,oam.length)};
 if(chrRam)a.chr=dec(s.chr,chr.length);
 panic();
 ram.set(a.ram);sram.set(a.sram);vram.set(a.vram);pram.set(a.pram);oam.set(a.oam);pa.set(s.pa);
 if(chrRam)chr.set(a.chr);
 nmiD=0;({A,X,Y,sp,pc,p,nmi,stall,bus}=s.cpu);pc&=0xffff;p=p&~16|32;intClr();
 ({ctrl,mask,vbl,s0,ovf,v,t,fx,w,oa,buf,pb,debt,latch,strobe}=s.ppu);latch2=s.ppu.latch2|0;
 if(s.de){deReset();[bgLo,bgHi,atLo,atHi,latL,latH,oddF]=s.de}else dePrime();
 ({vert,prgB,chrB,R,bsel,mlat,mcnt,mrel,men,irq,cpro=0,m63l=0}=s.map);one=-1;if(mapper==63)m63map(m63l);if(mapper==90){jy=JSON.parse(JSON.stringify(s.map.jy));jyUpd()}if(mapper==1){[m1s,m1c,m1ctl,m1c0,m1c1,m1p]=s.map.m1.map(v=>v|0);m1ls=-1;m1map()}if(mapper==5)m5Load(s.map.m5);
 [P[0],P[1],T,N,D].forEach((o,k)=>Object.assign(o,s.apu.ch[k]));
 if(s.apu.ch[3].pi===undefined){N.pi=Math.max(0,NPN.indexOf(N.per));D.ri=Math.max(0,DRN.indexOf(D.rate))}   /* states from before PAL support are NTSC */
 setRegion(s.reg|0);
 ({fc,fm,odd,ph,sm,sn}=s.apu);fIrq=s.apu.fIrq|0;fInh=s.apu.fInh|0;cyc=s.apu.cp|0;pRstUntil=cyc+(s.apu.pr|0);dmcReq=s.apu.dq|0;dmcDly=s.apu.dd|0;fDly=s.apu.fd|0;fNew=s.apu.fn|0;fClr=0;smF=0;if(fz)fdsApply(fz);epLoad(s.ep);epAc=epM=epN=0;
 for(const c of ch){c.cur=-1;c.curB=8192;c.curE=-1;c.trig=0}
 hit=-1;aclr();midiInit();
 /* while paused the screen would keep showing the old picture, so draw one frame of the loaded state */
 if(paused){frame();panic();aclr()}}
function saveState(){
 if(!running)return msg('Load a ROM before saving a state.');
 const n=+$('#ss').value,ok=slotPut(n,snapshot());refreshSlots();
 msg('State saved to slot '+n+(ok?'.':' (this session only, because browser storage is unavailable).'))}
function loadState(){
 if(!running)return msg('Load a ROM before loading a state.');
 const n=+$('#ss').value,txt=slotGet(n);
 if(!txt)return msg('Slot '+n+' is empty.');
 try{restore(txt);tasStop();msg('State loaded from slot '+n+'.')}
 catch(e){msg('Slot '+n+' could not be loaded. It is damaged or was saved by another version.')}}

function load(d){
 if(fdsIsDisk(d)){epHdr=0;return fdsLoad(d)}
 if(fdsIsBios(d))return fdsSetBios(d,1);
 if(d[0]!=78||d[1]!=69||d[2]!=83||d[3]!=26)return msg('That file is not a valid iNES (.nes) ROM.');
 const n2=(d[7]&12)==8,pb=d[4]|(n2&&(d[9]&15)!=15?(d[9]&15)<<8:0),cb=d[5],mp=d[6]>>4|d[7]&0xf0;
 if(![0,1,2,3,4,5,63,90].includes(mp))return msg('Mapper '+mp+' is not supported yet. Mappers 0, 1, 2, 3, 4, 5, 63 and 90 work, and .fds disks run with an FDS BIOS.');
 let off=16+(d[6]&4?512:0);
 prg=d.slice(off,off+pb*16384);off+=pb*16384;
 romBytes=d;romPrgOff=16+(d[6]&4?512:0);romChrOff=off;chrRam=!cb||mp==63;chr=cb&&mp!=63?d.slice(off,off+cb*8192):new Uint8Array(8192);
 mapper=mp;sram=new Uint8Array(mp==5?65536:8192);sub63=n2?d[8]>>4:0;vert=d[6]&1;hasRam=mp==63||d[8]>0||(d[6]&2)>0||mp==4||mp==1;epHdr=n2&&(d[7]&3)==3&&(d[13]&15)==4?1:0;   /* NES 2.0 extended console type 4: NES/Famicom with EPSM */
 romId=fnv(prg)+(chrRam?'r':fnv(chr));if(n2&&(d[12]&3)==1&&!reg){setRegion(1);try{localStorage.setItem('flipnes:region','1')}catch(x){}}
 tasStop(true);wake();reset();running=true;paused=false;refreshSlots();CHEATS.reload();$('#dbg').hidden=mp!=63;$('#fdsui').hidden=true;$('#p').textContent='Pause';EDITOR.reset();HEX.reset();msg('Running (mapper '+mp+')'+(epOn?(epHdr?', EPSM audio on (from the file header)':', EPSM audio on'):''))}
const file=f=>{if(f&&!/\.nes$/i.test(f.name)&&/\.(fm2|fm3|bk2|mmo|msm|r08|zip|fmv|fcm|nmv|txt)$/i.test(f.name))return tasLoad(f);return f&&f.arrayBuffer().then(b=>{if(EDITOR.dirty()&&!confirm('You have unsaved tile edits. Load another ROM anyway?'))return;prevName=romName;romName=f.name;load(new Uint8Array(b))})};
$('#f').onchange=e=>file(e.target.files[0]);
$('#fb').onchange=e=>{const f=e.target.files[0];e.target.value='';if(!f)return;f.arrayBuffer().then(b=>{const d=new Uint8Array(b);if(d.length==8192&&d[0x1ffd]>=0xe0){prevName=romName;fdsSetBios(d,1)}else msg('That does not look like an FDS BIOS (it should be an 8192 byte disksys.rom).')})};
$('#fside').onchange=e=>{const v=+e.target.value;fdsIns=0;fd.nr=1;clearTimeout(fdsTm);
 if(v<0)return msg('Disk ejected.');
 msg('Changing disk...');fdsTm=setTimeout(()=>{fdsSide=v;fdsIns=1;fd.pos=0;fd.gap=0;fd.nr=1;fd.spin=FDS_SPIN;msg('Inserted '+e.target.selectedOptions[0].textContent+'.')},1200)};
$('#fsave').onclick=fdsSaveDisk;
$('#fpat').checked=fdsPatchOn;$('#fpat').onchange=e=>{fdsPatchOn=e.target.checked;try{localStorage.setItem('flipnes:fdspatch',fdsPatchOn?'1':'0')}catch(x){}fdsApplyPatch();msg('FlipNES BIOS look '+(fdsPatchOn?'on':'off')+'. Load the disk again to use it.')};
addEventListener('dragover',e=>e.preventDefault());
addEventListener('drop',e=>{e.preventDefault();file(e.dataTransfer.files[0])});
$('#p').onclick=()=>{if(!running)return;paused=!paused;if(paused)panic();$('#p').textContent=paused?'Resume':'Pause'};
$('#r').onclick=()=>{if(running){tasStop();reset();msg('Hard reset.')}};
$('#sr').onclick=()=>{if(running){tasStop();softReset();msg('Soft reset.')}};
$('#sv').onclick=saveState;$('#ld').onclick=loadState;
/* ---- Customizable controls. CTL holds, for each NES button, two keyboard codes (players 1 and 2) and two gamepad button numbers; KM and KM2
   (key code -> button bits) and PADM (gamepad button numbers -> bits) are rebuilt from it whenever it changes. Kept in localStorage. ---- */
const BTNS=[['Up',16],['Down',32],['Left',64],['Right',128],['B',2],['A',1],['Select',4],['Start',8]];
const DEF_CTL={k1:{Up:['ArrowUp'],Down:['ArrowDown'],Left:['ArrowLeft'],Right:['ArrowRight'],B:['KeyZ'],A:['KeyX'],Select:['ShiftLeft','ShiftRight'],Start:['Enter']},
 k2:{Up:['KeyW'],Down:['KeyS'],Left:['KeyA'],Right:['KeyD'],B:['KeyF'],A:['KeyG'],Select:['KeyR'],Start:['KeyT']},
 pad:{Up:[12],Down:[13],Left:[14],Right:[15],B:[0,2],A:[1,3],Select:[8],Start:[9]}};
const ctlNorm=a=>[a[0]??null,a[1]??null];
let CTL={};
function ctlDefaults(g){for(const[b]of BTNS){CTL[g]=CTL[g]||{};CTL[g][b]=ctlNorm(DEF_CTL[g][b])}}
for(const g of['k1','k2','pad'])ctlDefaults(g);
try{const j=JSON.parse(localStorage.getItem('flipnes:controls')||'null');
 if(j)for(const g of['k1','k2','pad'])if(j[g])for(const[b]of BTNS){const a=j[g][b];
  if(Array.isArray(a)&&a.length<=2&&a.every(v=>v===null||(g=='pad'?Number.isInteger(v)&&v>=0&&v<64:typeof v=='string'&&v.length<30)))CTL[g][b]=ctlNorm(a)}}catch(x){}
const KM={},KM2={};let PADM=[];
function ctlBuild(){for(const k in KM)delete KM[k];for(const k in KM2)delete KM2[k];
 for(const[b,v]of BTNS){for(const c of CTL.k1[b])if(c)KM[c]=(KM[c]|0)|v;for(const c of CTL.k2[b])if(c)KM2[c]=(KM2[c]|0)|v}
 PADM=BTNS.map(([b,v])=>[CTL.pad[b].filter(i=>i!==null),v])}
ctlBuild();
addEventListener('keydown',e=>{wake();if(KM[e.code]){keys|=KM[e.code];e.preventDefault()}
 if(KM2[e.code]&&!e.ctrlKey&&!e.metaKey&&!e.altKey&&!e.target.matches('input,select,textarea')){keys2|=KM2[e.code];e.preventDefault()}});
addEventListener('keydown',e=>{if(e.repeat||e.ctrlKey||e.metaKey||e.altKey)return;
 if(e.code=='F5'){e.preventDefault();saveState()}
 else if(e.code=='F7'){e.preventDefault();loadState()}
 else if(e.code=='F9'){e.preventDefault();$('#gr').click()}
 else if(/^Digit[1-4]$/.test(e.code)){$('#ss').value=e.code[5];msg('Slot '+e.code[5]+' selected.')}});
addEventListener('keyup',e=>{if(KM[e.code]){keys&=~KM[e.code];e.preventDefault()}
 if(KM2[e.code]){keys2&=~KM2[e.code];if(!e.target.matches('input,select,textarea'))e.preventDefault()}});
addEventListener('blur',()=>{keys=0;keys2=0});   /* no stuck buttons after switching windows */
/* Gamepads: the first one connected is player 1, the second is player 2 (standard layout: bottom/left face buttons = B, right/top = A). */
function gpMask(p){let m=0;const b=i=>p.buttons[i]&&p.buttons[i].pressed,ax=p.axes||[];
 for(const[l,v]of PADM)for(const i of l)if(b(i))m|=v;
 if(ax[1]<-.5)m|=16;if(ax[1]>.5)m|=32;if(ax[0]<-.5)m|=64;if(ax[0]>.5)m|=128;return m}   /* the left stick always steers too */
function pollPads(){if(!navigator.getGamepads)return;let g;try{g=[...navigator.getGamepads()].filter(p=>p&&p.connected)}catch(x){return}
 gpk=g[0]?gpMask(g[0]):0;gpk2=g[1]?gpMask(g[1]):0}
/* Controls panel: click a box, press a key (or a gamepad button) to bind it. A key already used elsewhere moves to the new button. */
const ctlEl=$('#ctlg'),ctlM=$('#ctm'),CTL_HELP=ctlM.textContent;let cap=null;
const KN={ArrowUp:'Up arrow',ArrowDown:'Down arrow',ArrowLeft:'Left arrow',ArrowRight:'Right arrow',ShiftLeft:'Left Shift',ShiftRight:'Right Shift',Enter:'Enter',Space:'Space',Backspace:'Backspace',Slash:'/',Period:'.',Comma:',',Semicolon:';',Quote:"'",BracketLeft:'[',BracketRight:']',Backslash:'\\',Minus:'-',Equal:'=',Backquote:'`'};
const keyName=c=>!c?'\u2014':KN[c]||c.replace(/^Key|^Digit/,'').replace(/^Numpad/,'Num ');
const ctlSay=t=>{ctlM.textContent=t};
const ctlSave=()=>{try{localStorage.setItem('flipnes:controls',JSON.stringify(CTL))}catch(x){}};
const CT_TITLE={k1:'Player 1 keyboard',k2:'Player 2 keyboard',pad:'Gamepad buttons (both pads)'};
function ctlRender(){
 const sec=g=>`<h4>${CT_TITLE[g]}</h4><table class="ctt"><tr><th></th><th>Primary</th><th>Alternate</th></tr>`+BTNS.map(([b])=>`<tr><td>${b}</td>`+[0,1].map(i=>{
  const v=CTL[g][b][i],on=cap&&cap.g==g&&cap.b==b&&cap.i==i;
  return`<td><button class="ctk${on?' on':''}" data-g="${g}" data-b="${b}" data-i="${i}" aria-label="${CT_TITLE[g]}, ${b}, ${i?'alternate':'primary'}">${on?'Press\u2026':g=='pad'?(v===null?'\u2014':'Button '+v):keyName(v)}</button></td>`}).join('')+'</tr>').join('')+
  `</table><button data-reset="${g}">Reset ${CT_TITLE[g].toLowerCase()}</button>`;
 ctlEl.innerHTML=sec('k1')+sec('k2')+sec('pad');
 const f=(g,b)=>CTL[g][b].filter(Boolean).map(keyName).join(' or ')||'\u2014',mv=g=>['Up','Down','Left','Right'].map(b=>f(g,b)).join(' / ');
 $('#cth').innerHTML=['k1','k2'].map((g,n)=>`<tr><td>P${n+1} move</td><td>${mv(g)}</td><td>P${n+1} A / B</td><td>${f(g,'A')} / ${f(g,'B')}</td></tr><tr><td>P${n+1} Start</td><td>${f(g,'Start')}</td><td>P${n+1} Select</td><td>${f(g,'Select')}</td></tr>`).join('')}
function ctlEnd(msg){cap=null;ctlRender();ctlSay(msg||CTL_HELP)}
function ctlSet(v){const{g,b,i}=cap;let moved='';
 if(v!==null){const gs=g=='pad'?['pad']:['k1','k2'];
  for(const g2 of gs)for(const[b2]of BTNS)for(let j=0;j<2;j++)if(CTL[g2][b2][j]===v&&!(g2==g&&b2==b&&j==i)){CTL[g2][b2][j]=null;moved=' (moved from '+(g2=='pad'?'':CT_TITLE[g2].replace(' keyboard','')+' ')+b2+')'}}
 CTL[g][b][i]=v;ctlBuild();keys=keys2=0;ctlSave();
 ctlEnd(v===null?'Cleared.':(g=='pad'?'Button '+v:keyName(v))+' is now '+(g=='pad'?'':CT_TITLE[g].replace(' keyboard','')+' ')+b+moved+'.')}
const CT_RES=/^(F\d+|Digit[1-4]|Tab|Meta.*|OS.*|ContextMenu|CapsLock|NumLock|Control.*|Alt.*)$/;   /* the emulator's own keys, and keys that would trigger browser shortcuts */
addEventListener('keydown',e=>{if(!cap||cap.g=='pad')return;e.preventDefault();e.stopImmediatePropagation();if(e.repeat)return;
 if(e.code=='Escape')return ctlEnd('Cancelled.');
 if(e.code=='Backspace'||e.code=='Delete')return ctlSet(null);
 if(CT_RES.test(e.code))return ctlSay(keyName(e.code)+' is kept for the emulator or the browser. Press another key (Esc cancels).');
 ctlSet(e.code)},true);
function padCapTick(){if(!cap||cap.g!='pad')return;
 const gp=navigator.getGamepads?[...navigator.getGamepads()].filter(p=>p&&p.connected):[];
 if(!gp.length)ctlSay('No gamepad found yet. Press a button on it (Esc cancels).');
 for(const p of gp)for(let i=0;i<p.buttons.length;i++){const k=p.index+':'+i;
  if(p.buttons[i].pressed){if(!cap.held.has(k))return ctlSet(i)}else cap.held.delete(k)}
 requestAnimationFrame(padCapTick)}
ctlEl.addEventListener('click',e=>{const t=e.target.closest('button');if(!t)return;
 if(t.dataset.reset){const g=t.dataset.reset;ctlDefaults(g);ctlBuild();keys=keys2=0;ctlSave();return ctlEnd(CT_TITLE[g]+' reset to the defaults.')}
 const{g,b,i}=t.dataset;if(!g)return;cap={g,b,i:+i,held:new Set()};
 if(g=='pad'){const gp=navigator.getGamepads?[...navigator.getGamepads()].filter(p=>p&&p.connected):[];for(const p of gp)p.buttons.forEach((bt,n)=>{if(bt.pressed)cap.held.add(p.index+':'+n)});
  ctlRender();ctlSay('Press the gamepad button for '+b+' (Esc cancels, Backspace clears).');
  ctlEl.querySelector('.ctk.on').focus();padCapTick()}
 else{ctlRender();ctlSay('Press the key for '+CT_TITLE[g].replace(' keyboard','')+' '+b+' (Esc cancels, Backspace clears).');ctlEl.querySelector('.ctk.on').focus()}});
addEventListener('keydown',e=>{if(cap&&cap.g=='pad'){if(e.code=='Escape'){e.preventDefault();e.stopImmediatePropagation();ctlEnd('Cancelled.')}else if(e.code=='Backspace'||e.code=='Delete'){e.preventDefault();e.stopImmediatePropagation();ctlSet(null)}}},true);
$('#ctl').addEventListener('toggle',e=>{if(!e.target.open&&cap)ctlEnd()});
ctlRender();

/* ---- Touch controls (off by default). Each finger is tracked by pointer id, so D-pad + A + B can be held together,
   and a finger can slide between buttons. Touch bits (tk) are kept apart from keyboard bits (keys). ---- */
let tk=0;const tp=new Map(),pad=$('#pad'),padKeys=[...document.querySelectorAll('#pad [data-k]')];
function setTk(){tk=0;for(const b of tp.values())tk|=b;for(const e of padKeys)e.classList.toggle('on',(tk&+e.dataset.k)!=0)}
function padHit(e){
 const el=document.elementFromPoint(e.clientX,e.clientY);if(!el)return 0;
 const d=el.closest('.dpad');
 if(d){const r=d.getBoundingClientRect(),dx=e.clientX-(r.left+r.width/2),dy=e.clientY-(r.top+r.height/2),m=Math.hypot(dx,dy);
  if(m<r.width*.12)return 0;   /* dead zone in the middle */
  return(Math.abs(dx)/m>.38?(dx<0?64:128):0)|(Math.abs(dy)/m>.38?(dy<0?16:32):0)}   /* 8-way: diagonals between 22.5 and 67.5 degrees */
 const k=el.closest('[data-k]');return k?+k.dataset.k:0}
pad.addEventListener('pointerdown',e=>{e.preventDefault();wake();try{pad.setPointerCapture(e.pointerId)}catch(x){}tp.set(e.pointerId,padHit(e));setTk()});
pad.addEventListener('pointermove',e=>{if(tp.has(e.pointerId)){tp.set(e.pointerId,padHit(e));setTk()}});
const padEnd=e=>{if(tp.delete(e.pointerId))setTk()};
pad.addEventListener('pointerup',e=>{padEnd(e);wake()});
pad.addEventListener('pointercancel',padEnd);
pad.addEventListener('contextmenu',e=>e.preventDefault());
addEventListener('blur',()=>{tp.clear();setTk()});
function setTouch(on){pad.hidden=!on;document.body.classList.toggle('tc',on);
 $('#tc').textContent='Touch controls: '+(on?'on':'off');$('#tc').setAttribute('aria-pressed',on);if(!on){tp.clear();setTk()}}
$('#tc').onclick=()=>{setTouch(pad.hidden);try{localStorage.setItem('flipnes:touch',pad.hidden?'0':'1')}catch(x){}};
try{if(localStorage.getItem('flipnes:touch')=='1')setTouch(true)}catch(x){}
for(const t of['pointerdown','pointerup','touchend','click'])addEventListener(t,wake,{passive:true});
document.addEventListener('visibilitychange',()=>{if(!document.hidden)wake()});
$('#swp').checked=swOn;$('#swp').onchange=e=>{swOn=e.target.checked;try{localStorage.setItem('flipnes:sweep',swOn?'1':'0')}catch(x){}msg('Pulse sweep registers: '+(swOn?'on':'off'))};
$('#rg').onchange=e=>{setRegion(+e.target.value);try{localStorage.setItem('flipnes:region',e.target.value)}catch(x){}};
try{if(localStorage.getItem('flipnes:region')=='1')setRegion(1)}catch(x){}
try{const v=+localStorage.getItem('flipnes:adelay2');if([30,50,100,160].includes(v))adMs=v}catch(x){}
$('#ad').value=adMs;
$('#ad').onchange=e=>{adMs=+e.target.value;setAD();aclr();try{localStorage.setItem('flipnes:adelay2',adMs)}catch(x){}};
$('#epsm').value=epMode;$('#epsm').onchange=e=>{epMode=+e.target.value;try{localStorage.setItem('flipnes:epsm',epMode)}catch(x){}epUpd();msg('EPSM audio: '+(epOn?'on':epMode==2?'off':'waiting for the game to use it')+'.')};
{const s=$('#epsmv');let b=0,bd=9;for(let i=0;i<s.options.length;i++){const d=Math.abs(+s.options[i].value-epVol);if(d<bd){bd=d;b=i}}s.selectedIndex=b;epVol=+s.value;
 s.onchange=e=>{epVol=+e.target.value;try{localStorage.setItem('flipnes:epsmvol',epVol)}catch(x){}}}
$('#o').onchange=e=>{panic();const v=e.target.value;crush=/^(apuc|sync|syn2c)$/.test(v);out=crush?v.slice(0,-1):v;wake();if(ac){setBus();if(crush)startCrush()}aclr();midiInit()};
$('#mb').onclick=async()=>{try{ma=await navigator.requestMIDIAccess();const s=$('#o');
 for(const o of ma.outputs.values())if(![...s.options].some(x=>x.value==o.id))s.add(new Option(o.name,o.id));
 msg(ma.outputs.size?'MIDI outputs added to the Sound menu.':'No MIDI outputs found.')}
 catch(e){msg('Web MIDI is not available in this browser or page.')}};
const DO='<option value="-1">Game</option><option value="0">12.5%</option><option value="1">25%</option><option value="2">50%</option><option value="3">75%</option>';
const ST=[['Pulse 1 duty',DO],['Pulse 2 duty',DO],['Triangle wave',DO.replace('Game','Game (triangle)')],['Noise mode','<option value="-1">Game</option><option value="0">Long</option><option value="1">Short (metallic)</option>']];
$('#dd').innerHTML='<label>Both pulses duty <select id="dB">'+DO+'<option value="x" hidden>Custom</option></select></label>'+ST.map((x,k)=>`<label>${x[0]} <select id="d${k}">${x[1]}</select></label>`).join('');
/* "Both pulses" sets Pulse 1 and Pulse 2 together, so sound effects (usually on one pulse) and music (the other) change at once */
const syncB=()=>{$('#dB').value=dov[0]==dov[1]?dov[0]:'x'};
$('#dB').onchange=e=>{const v=+e.target.value;dov[0]=dov[1]=v;$('#d0').value=$('#d1').value=v};
ST.forEach((x,k)=>$('#d'+k).onchange=e=>{dov[k]=+e.target.value;syncB()});
/* ---- TAS movie playback ----
   Reads FCEUX .fm2/.fm3 (text), BizHawk .bk2 (zip), Mesen text movies (zip with Input.txt) and raw .r08 files.
   A movie holds one input byte per frame for each pad (plus reset commands). It is played from power-on.
   Input for movie frame N is switched in at the start of vblank (scanline 241), which is where FCEUX starts its frame,
   so the game's NMI poll sees it. Lag frames count as frames, as they do in every one of these formats. */
let tasMovie=null,tas=null,tasSpd=1,ffw=false,latch2=0;
let keys2=0,gpk=0,gpk2=0;   /* keys2: player 2 keyboard bits; gpk, gpk2: gamepad bits for players 1 and 2 */
const inp=()=>tas&&tas.on?tas.cur:keys|tk|gpk,inp2=()=>tas&&tas.on?(tas.live2?tas.cur2|keys2|gpk2:tas.cur2):keys2|gpk2;
const tasSay=t=>{$('#mv').textContent=t},TASBTN={R:128,L:64,D:32,U:16,T:8,S:4,B:2,A:1};
const tasPad=s=>{let v=0;for(const c of s)v|=TASBTN[c]||0;return v};
const tasMake=(fmt,c,a,b,x)=>({fmt,n:c.length,cmd:Uint8Array.from(c),p1:Uint8Array.from(a),p2:Uint8Array.from(b),...x});
function tasParseText(txt,fmt){
 const hd={},c=[],a=[],b=[];
 for(const raw of txt.split(/\r?\n/)){
  if(raw[0]=='|'){const g=raw.split('|').slice(1);let k=0,cmd=0;
   if(/^\d+$/.test(g[0])){cmd=+g[0];k=1}
   c.push(cmd);a.push(tasPad(g[k]||''));b.push(tasPad(g[k+1]||''))}
  else{const m=/^(\w+)\s+(.*)$/.exec(raw);if(m)hd[m[1]]=m[2].trim()}}
 if(hd.binary==='1')throw Error('this movie stores its input as binary, which is not supported. In FCEUX, save it as a text FM2.');
 if(hd.savestate!==undefined)throw Error('this movie starts from a savestate, not from power-on. Savestate-based movies are not supported.');
 if(!c.length)throw Error('no input lines (they start with "|") were found.');
 return tasMake(fmt,c,a,b,{pal:hd.palFlag===undefined?undefined:hd.palFlag==='1',rom:hd.romFilename,
  note:hd.fourscore==='1'?'Four Score movie: only players 1 and 2 are used':''})}
function tasParseBK2(log,hdr){
 if(/^StartsFromSavestate\s+true/im.test(hdr)||/^StartsFromSaveRam\s+true/im.test(hdr))throw Error('this movie starts from a savestate or save RAM, not from power-on.');
 const pl=/^Platform\s+(\S+)/im.exec(hdr);if(pl&&!/^(NES|FDS|Famicom)$/i.test(pl[1]))throw Error('this movie is for '+pl[1]+', not the NES.');
 let names=null;const rows=[];
 for(const raw of log.split(/\r?\n/)){const l=raw.trim();
  if(l.startsWith('LogKey:'))names=l.slice(7).replace(/#/g,'|').split('|').map(s=>s.trim()).filter(Boolean);
  else if(l[0]=='|')rows.push(l.replace(/\|/g,''))}
 if(!names||!rows.length)throw Error('the input log has no LogKey or no frames.');
 if(rows[0].length!=names.length)throw Error('the input log has a layout this emulator does not understand (extra analog controls?).');
 const BB={Up:16,Down:32,Left:64,Right:128,Start:8,Select:4,B:2,A:1},btn=[];let ri=-1,pi=-1;
 names.forEach((n,i)=>{const m=/^P([12]) (\w+)$/.exec(n);if(m&&BB[m[2]])btn.push([i,+m[1],BB[m[2]]]);else if(n=='Reset')ri=i;else if(n=='Power')pi=i});
 const on=ch=>ch!==undefined&&ch!='.'&&ch!=' ',c=[],a=[],b=[];
 for(const r of rows){let x=0,y=0;for(const[i,p,m]of btn)if(on(r[i])){if(p==1)x|=m;else y|=m}
  c.push((ri>=0&&on(r[ri])?1:0)|(pi>=0&&on(r[pi])?2:0));a.push(x);b.push(y)}
 const g=/^GameName\s+(.*)$/im.exec(hdr);
 return tasMake('BK2',c,a,b,{rom:g&&g[1].trim(),note:''})}
function tasParseRaw(u,two){
 const k=two?2:1,n=Math.floor(u.length/k),c=[],a=[],b=[];
 /* assumed bit order (TASBot convention): A is the top bit, then B, Select, Start, Up, Down, Left, Right */
 const f=v=>{let o=0;for(let i=0;i<8;i++)if(v>>(7-i)&1)o|=1<<i;return o};
 for(let i=0;i<n;i++){c.push(0);a.push(f(u[i*k]));b.push(two?f(u[i*k+1]):0)}
 if(!n)throw Error('the file is empty.');
 return tasMake('R08',c,a,b,{note:'bit order assumed: A is the top bit'})}
async function tasUnzip(u){
 const dv=new DataView(u.buffer,u.byteOffset,u.byteLength);let e=u.length-22;
 while(e>=0&&dv.getUint32(e,true)!=0x06054b50)e--;
 if(e<0)throw Error('this zip file is damaged.');
 const n=dv.getUint16(e+10,true),files=new Map();let o=dv.getUint32(e+16,true);
 for(let i=0;i<n;i++){
  if(dv.getUint32(o,true)!=0x02014b50)throw Error('this zip file is damaged.');
  const meth=dv.getUint16(o+10,true),csz=dv.getUint32(o+20,true),nl=dv.getUint16(o+28,true),xl=dv.getUint16(o+30,true),cl=dv.getUint16(o+32,true),lh=dv.getUint32(o+42,true),
   name=new TextDecoder().decode(u.subarray(o+46,o+46+nl));
  files.set(name,async()=>{const s=lh+30+dv.getUint16(lh+26,true)+dv.getUint16(lh+28,true),d=u.subarray(s,s+csz);
   if(meth==0)return d;
   if(meth!=8)throw Error('this zip uses a compression method that is not supported.');
   if(typeof DecompressionStream=='undefined')throw Error('this browser cannot unpack zip files.');
   return new Uint8Array(await new Response(new Blob([d]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer())});
  o+=46+nl+xl+cl}
 return files}
async function tasParseZip(u){
 const f=await tasUnzip(u),td=new TextDecoder(),find=n=>{for(const[k,v]of f)if(k.split('/').pop().toLowerCase()==n)return v};
 const il=find('input log.txt'),hd=find('header.txt');
 if(il)return tasParseBK2(td.decode(await il()),hd?td.decode(await hd()):'');
 const mi=find('input.txt');
 if(mi)return tasParseText(td.decode(await mi()),'Mesen');
 throw Error('no input log was found inside this zip file.')}
async function tasLoad(f){
 try{
  const u=new Uint8Array(await f.arrayBuffer()),sig=String.fromCharCode(u[0],u[1],u[2],u[3]);let m;
  if(u[0]==0x50&&u[1]==0x4b)m=await tasParseZip(u);
  else if(sig=='FMV\x1a')throw Error('Famtasia .fmv is a binary format that is not supported. Convert it to FM2 first (FCEUX or the TASVideos converters).');
  else if(sig=='FCM\x1a'||sig=='NMOV')throw Error('this binary movie format is not supported. Convert it to FM2 first.');
  else if(/\.r08$/i.test(f.name))m=tasParseRaw(u,$('#tr2').checked);
  else m=tasParseText(new TextDecoder().decode(u),/\.fm3$/i.test(f.name)?'FM3':'FM2');
  tasMovie=m;
  const info=m.fmt+' movie, '+m.n+' frames'+(m.rom?', made for "'+m.rom+'"':'')+(m.note?' ('+m.note+')':'')+'.';
  if(running)tasStart(info+' ');else tasSay(info+' Load a ROM, then press Play movie.')
 }catch(e){tasSay('Could not read that movie: '+e.message)}}
const tasRam=()=>{const m=+$('#trm').value;for(let i=0;i<2048;i++)ram[i]=m==2?255:m==1?(i&4?255:0):0};
function tasStart(pre){
 if(!tasMovie)return tasSay('Load a TAS movie first.');
 if(!running)return tasSay('Load a ROM first, then press Play movie.');
 if(tasMovie.pal!==undefined&&(tasMovie.pal?1:0)!=reg)setRegion(tasMovie.pal?1:0);
 reset();tasRam();latch2=0;tas={m:tasMovie,pos:0,cur:0,cur2:0,on:true,shown:'',hi:-1,hAt:0,armed:0,ci:-1,pcmd:0,live2:!tasMovie.p2.some(v=>v)};   /* live2: the movie has no player 2 input, so player 2 stays under your control */
 paused=false;$('#p').textContent='Pause';wake();tasSay((pre||'')+'Playing from power-on...'+(tas.live2?' Player 2 is free (the movie has no player 2 input).':''))}
function tasStop(quiet){if(tas&&tas.on&&!quiet)tasSay('Movie stopped. You have control.');tas=null}
/* Soft reset = the console's reset button. Nothing is cleared: RAM, nametables, palette RAM, OAM and the A, X and Y registers keep their values.
   CPU: SP drops by 3 (the reset sequence's dummy pushes), I is set, PC loads the reset vector. PPU: PPUCTRL, PPUMASK, the scroll and the $2007 read buffer are cleared,
   the write toggle resets, and the reset flag blocks register writes again. APU: acts as $4015=0, and the frame counter restarts with its last $4017 mode and inhibit bit. */
function softReset(){panic();apuW(0x4015,0);apuW(0x4017,(fDly?fNew:fm)<<7|fInh<<6);ctrl=mask=0;mk=0;mkP=-1;vP=-1;w=0;fx=0;t=0;buf=0;pRstUntil=cyc+RSTC();sp=sp-3&255;p|=4;nmi=0;stall=0;dmcReq=dmcDly=0;pc=rd(0xfffc)|rd(0xfffd)<<8;intClr()}
/* Input offset: movie frame index = floor(frame - offset). A fractional offset (-2.5, -2.6...) means the movie's input does not change at vblank but part-way through the frame:
   the input for the next movie frame is switched in at the dot where (frame - offset) crosses a whole number, so it lands inside the frame, between the game's two controller reads. */
function tasEnter(i,late){
 const m=tas.m;
 if(i<0||i>=m.n){tas.cur=tas.cur2=0;return}
 if(i!==tas.ci){tas.ci=i;const c=m.cmd[i];if(c){if(late)tas.pcmd=c;else if(c&2){reset();tasRam()}else if(c&1)softReset()}}
 tas.cur=m.p1[i];tas.cur2=m.p2[i]}
function tasHalf(){   /* called from atick() on the dot the part-frame switch is due */
 const h=tas.hi;tas.hi=-1;if(h>=0)tasEnter(h,true)}
function tasTick(){
 if(!tas||!tas.on)return;
 if(tas.pcmd){const c=tas.pcmd;tas.pcmd=0;if(c&2){reset();tasRam()}else if(c&1)softReset()}
 const m=tas.m,off=parseFloat($('#tof').value)||0,t=tas.pos++-off,i=Math.floor(t+1e-9),fr=t-i;
 if(i>=m.n){tas.cur=tas.cur2=0;tas.on=false;tasSay('Movie finished after '+m.n+' frames. You have control again.');return}
 tasEnter(i,false);
 tas.hi=-1;
 if(fr>1e-6){const at=241*341+(1-fr)*SL*341,wrap=at>=SL*341;tas.hi=i+1;tas.hAt=wrap?at-SL*341:at;tas.armed=wrap?0:1}
 if(i<0){tas.cur=tas.cur2=0;return}
 if(!ffw||!(i&7)){const bt=v=>[...'RLDUTSBA'].map(k=>v&TASBTN[k]?k:'.').join(''),s='Frame '+i+' / '+m.n+'   P1 '+bt(tas.cur)+'  P2 '+bt(tas.live2?tas.cur2|keys2|gpk2:tas.cur2);if(s!=tas.shown){tas.shown=s;tasSay(s)}}}
$('#tf').onchange=e=>{const f=e.target.files[0];e.target.value='';if(f)tasLoad(f)};
$('#tpl').onclick=()=>tasStart();
$('#tst').onclick=()=>tasStop();
$('#tfs').onclick=()=>{if(running&&paused)frame();else tasSay('Frame step works while the game is paused.')};
$('#tsp').onchange=e=>{tasSpd=+e.target.value;ffw=tasSpd>1;aclr()};
let last=0,acc=0;
function loop(ts){requestAnimationFrame(loop);acc+=(ts-last)*tasSpd;last=ts;if(acc>100*tasSpd)acc=100*tasSpd;
 if(running&&!paused){const t0=performance.now();while(acc>=FT){pollPads();frame();acc-=FT;if(tasSpd>1&&performance.now()-t0>12){acc=0;break}}}else acc=0}
requestAnimationFrame(loop);

/* ---- Tile & sprite editor ----
   Works straight on the live chr[] / prg[] arrays, so edits show in the running game at once.
   A tile is 16 bytes: 8 bytes of low bits, then 8 bytes of high bits. A "block" is w x h tiles edited as one picture.
   Save ROM copies the original file and writes prg (and chr, when it is real CHR ROM) back at the offsets noted by load(). */
const EDITOR=(()=>{
const E=id=>document.getElementById(id);
const ed={src:0,page:0,t:0,w:1,h:1,ord:0,tool:0,pen:1,pal:'gray',cust:[0x0f,0x16,0x27,0x30],hist:[],redo:[],clip:null,drawing:0,col:1,dirty:0,px:null,last:-1,raf:0,sig:''};
const buf=()=>ed.src?prg:chr,ready=()=>!!(prg&&chr);
const nt=()=>buf().length>>4,np=()=>Math.max(1,buf().length+4095>>12);
const hx=(n,l)=>n.toString(16).toUpperCase().padStart(l,'0');
const PC=PAL.map(p=>'rgb('+(p&255)+','+(p>>8&255)+','+(p>>16&255)+')');
const toff=(bx,by)=>{const o=(ed.t+(ed.ord?bx*ed.h+by:by*16+bx))*16;return o+16<=buf().length?o:-1};
function pidx(){const p=ed.pal;if(p=='gray')return[0x0f,0x00,0x10,0x30];if(p=='c')return ed.cust;
 const b=p[0]=='g'?0:16,k=+p[1];return[pram[0],pram[b+k*4+1],pram[b+k*4+2],pram[b+k*4+3]]}
function loadPx(){const W=ed.w*8,H=ed.h*8,px=new Uint8Array(W*H),b=buf();
 for(let by=0;by<ed.h;by++)for(let bx=0;bx<ed.w;bx++){const o=toff(bx,by);if(o<0)continue;
  for(let y=0;y<8;y++){const l=b[o+y],h=b[o+y+8];for(let x=0;x<8;x++)px[(by*8+y)*W+bx*8+x]=l>>(7-x)&1|(h>>(7-x)&1)<<1}}
 ed.px=px}
function putPx(){const W=ed.w*8,b=buf(),px=ed.px;
 for(let by=0;by<ed.h;by++)for(let bx=0;bx<ed.w;bx++){const o=toff(bx,by);if(o<0)continue;
  for(let y=0;y<8;y++){let l=0,h=0;for(let x=0;x<8;x++){const c=px[(by*8+y)*W+bx*8+x];l|=(c&1)<<(7-x);h|=(c>>1)<<(7-x)}b[o+y]=l;b[o+y+8]=h}}}
/* undo / redo: snapshots of the tiles in the block */
const snapBlock=()=>{const b=buf(),o=[];for(let by=0;by<ed.h;by++)for(let bx=0;bx<ed.w;bx++){const f=toff(bx,by);if(f>=0)o.push([f,b.slice(f,f+16)])}return{s:ed.src,o}};
const snapSame=h=>{const b=h.s?prg:chr;return{s:h.s,o:h.o.map(x=>[x[0],b.slice(x[0],x[0]+16)])}};
const applySnap=h=>{const b=h.s?prg:chr;for(const[o,d]of h.o)b.set(d,o)};
const touch=s=>{if(s||!chrRam)ed.dirty=1};
function pushHist(){ed.hist.push(snapBlock());if(ed.hist.length>100)ed.hist.shift();ed.redo.length=0}
function undo(){const h=ed.hist.pop();if(!h)return;ed.redo.push(snapSame(h));applySnap(h);touch(h.s);refresh()}
function redo(){const h=ed.redo.pop();if(!h)return;ed.hist.push(snapSame(h));applySnap(h);touch(h.s);refresh()}
/* drawing */
const sh=E('edsh'),shx=sh.getContext('2d'),shi=shx.createImageData(128,128),sh32=new Uint32Array(shi.data.buffer);
function drawSheet(){const c=pidx().map(i=>PAL[i&63]),b=buf(),base=ed.page*4096;
 for(let t=0;t<256;t++){const o=base+t*16,tx=(t&15)*8,ty=(t>>4)*8;
  for(let y=0;y<8;y++){const l=b[o+y]|0,h=b[o+y+8]|0;
   for(let x=0;x<8;x++)sh32[(ty+y)*128+tx+x]=c[l>>(7-x)&1|(h>>(7-x)&1)<<1]}}
 shx.putImageData(shi,0,0);shx.strokeStyle='#f0f';shx.lineWidth=1;
 for(let by=0;by<ed.h;by++)for(let bx=0;bx<ed.w;bx++){const o=toff(bx,by);if(o<0)continue;const i=o>>4;if(i>>8!=ed.page)continue;shx.strokeRect((i&15)*8+.5,(i>>4&15)*8+.5,7,7)}}
const cv=E('edc');
function drawEd(){const W=ed.w*8,H=ed.h*8,S=Math.max(2,Math.floor(320/W)),c=pidx(),g=cv.getContext('2d');
 if(cv.width!=W*S||cv.height!=H*S){cv.width=W*S;cv.height=H*S}cv.style.width=W*S+'px';
 for(let y=0;y<H;y++)for(let x=0;x<W;x++){g.fillStyle=PC[c[ed.px[y*W+x]]&63];g.fillRect(x*S,y*S,S,S)}
 if(E('edg').checked&&S>=6){g.lineWidth=1;g.strokeStyle='rgba(128,128,128,.5)';g.beginPath();
  for(let x=1;x<W;x++)if(x%8){g.moveTo(x*S+.5,0);g.lineTo(x*S+.5,H*S)}for(let y=1;y<H;y++)if(y%8){g.moveTo(0,y*S+.5);g.lineTo(W*S,y*S+.5)}g.stroke()}
 if(W>8||H>8){g.strokeStyle='rgba(255,0,255,.6)';g.beginPath();
  for(let x=8;x<W;x+=8){g.moveTo(x*S+.5,0);g.lineTo(x*S+.5,H*S)}for(let y=8;y<H;y+=8){g.moveTo(0,y*S+.5);g.lineTo(W*S,y*S+.5)}g.stroke()}}
function palSync(){for(let i=0;i<64;i++){const p=PAL[i];PC[i]='rgb('+(p&255)+','+(p>>8&255)+','+(p>>16&255)+')'}
 E('edcg').innerHTML=PC.map((c,i)=>`<i data-c="${i}" style="background:${c}" title="$${hx(i,2)}"></i>`).join('');draw()}
function paintPen(){const c=pidx();E('edpen').innerHTML=c.map((n,i)=>`<i data-p="${i}" class="${i==ed.pen?'on':''}" style="background:${PC[n&63]}" title="Colour ${i}"></i>`).join('');
 E('edcg').hidden=ed.pal!='c'}
function paint(){if(!E('ed').open)return;
 if(!ready()){E('ednote').textContent='Load a .nes ROM to start editing.';return}
 drawSheet();drawEd();paintPen();
 const o=toff(0,0),kind=ed.src?'PRG':'CHR';
 E('edpg').textContent='Bank '+(ed.page+1)+' / '+np();
 E('edinfo').textContent='Tile $'+hx(ed.t&255,2)+' of bank '+(ed.page+1)+(o>=0?', '+kind+' offset $'+hx(o,4):'');
 E('ednote').textContent=(ed.src?'PRG mode shows raw ROM bytes as tiles. Code looks like noise, so do not paint over it. Reset to see changes.'
  :chrRam?'This game draws from CHR RAM, so edits show live but the game may overwrite them and they cannot be saved. Try PRG mode.'
  :'Edits apply instantly.')+(ed.dirty?' Unsaved edits.':'')}
function draw(){if(ed.raf)return;ed.raf=requestAnimationFrame(()=>{ed.raf=0;paint()})}
function refresh(){if(!ready())return draw();loadPx();draw()}
function selTile(i){if(!ready())return;i=Math.max(0,Math.min(i,nt()-1));
 if(!ed.ord){let c=i&15,r=i>>4&15;c=Math.min(c,16-ed.w);r=Math.min(r,16-ed.h);i=i>>8<<8|r<<4|c}
 ed.t=i;ed.page=i>>8;refresh()}
const commit=()=>{putPx();touch(ed.src);draw()};
function fill(i,col){const W=ed.w*8,H=ed.h*8,p=ed.px,from=p[i];if(from==col)return;const st=[i];
 while(st.length){const j=st.pop();if(p[j]!=from)continue;p[j]=col;const x=j%W,y=j/W|0;if(x>0)st.push(j-1);if(x<W-1)st.push(j+1);if(y>0)st.push(j-W);if(y<H-1)st.push(j+W)}}
function stroke(i){const W=ed.w*8,p=ed.px;
 if(ed.last<0||ed.last==i)p[i]=ed.col;
 else{let x0=ed.last%W,y0=ed.last/W|0,x1=i%W,y1=i/W|0,dx=Math.abs(x1-x0),dy=-Math.abs(y1-y0),sx=x0<x1?1:-1,sy=y0<y1?1:-1,er=dx+dy;
  for(;;){p[y0*W+x0]=ed.col;if(x0==x1&&y0==y1)break;const e2=2*er;if(e2>=dy){er+=dy;x0+=sx}if(e2<=dx){er+=dx;y0+=sy}}}
 ed.last=i}
function pxAt(e){const r=cv.getBoundingClientRect(),W=ed.w*8,H=ed.h*8,x=Math.floor((e.clientX-r.left)/r.width*W),y=Math.floor((e.clientY-r.top)/r.height*H);
 return x>=0&&y>=0&&x<W&&y<H?y*W+x:-1}
cv.onpointerdown=e=>{if(!ready())return;e.preventDefault();const i=pxAt(e);if(i<0)return;
 const col=(e.button==2||e.buttons&2)?0:ed.pen;
 if(ed.tool==2){ed.pen=ed.px[i];paintPen();return}
 try{cv.setPointerCapture(e.pointerId)}catch(x){}
 pushHist();ed.col=col;
 if(ed.tool==1){fill(i,col);commit();return}
 ed.drawing=1;ed.last=-1;stroke(i);commit()};
cv.onpointermove=e=>{if(!ed.drawing)return;const i=pxAt(e);if(i>=0){stroke(i);commit()}};
const pend=()=>{ed.drawing=0;ed.last=-1};cv.onpointerup=pend;cv.onpointercancel=pend;cv.oncontextmenu=e=>e.preventDefault();
sh.onclick=e=>{if(!ready())return;const r=sh.getBoundingClientRect(),c=Math.min(15,Math.max(0,Math.floor((e.clientX-r.left)/r.width*16))),y=Math.min(15,Math.max(0,Math.floor((e.clientY-r.top)/r.height*16)));selTile(ed.page*256+y*16+c)};
/* block-wide actions */
function act(a){
 if(a=='oam')return drawOam();
 if(!ready())return;
 if(a=='undo')return undo();if(a=='redo')return redo();
 const W=ed.w*8,H=ed.h*8,p=ed.px;
 if(a=='copy'){ed.clip={W,H,px:p.slice()};return msg('Copied.')}
 if(a=='paste'){if(!ed.clip)return msg('Nothing copied yet.');pushHist();const c=ed.clip;
  for(let y=0;y<Math.min(H,c.H);y++)for(let x=0;x<Math.min(W,c.W);x++)p[y*W+x]=c.px[y*c.W+x];return commit()}
 if(a=='rot'&&W!=H)return msg('Rotate needs a square block (same width and height).');
 pushHist();const q=new Uint8Array(W*H);
 for(let y=0;y<H;y++)for(let x=0;x<W;x++){let v=0;
  if(a=='fh')v=p[y*W+W-1-x];else if(a=='fv')v=p[(H-1-y)*W+x];else if(a=='rot')v=p[(H-1-x)*W+y];
  else if(a=='sl')v=p[y*W+(x+1)%W];else if(a=='sr')v=p[y*W+(x+W-1)%W];
  else if(a=='su')v=p[(y+1)%H*W+x];else if(a=='sd')v=p[(y+H-1)%H*W+x];
  q[y*W+x]=v}
 p.set(q);commit()}
/* sprites on screen */
function sprPix(i,x,y){const h=ctrl&32?16:8,tl=oam[i*4+1],at=oam[i*4+2];if(at&64)x=7-x;if(at&128)y=h-1-y;
 const pa=h==8?(ctrl&8?0x1000:0)+tl*16+y:(tl&1)*0x1000+(tl&0xfe)*16+(y&8)*2+(y&7);
 return ppuRd(pa)>>(7-x)&1|(ppuRd(pa+8)>>(7-x)&1)<<1}
const oc=E('edoc'),ocx=oc.getContext('2d');
function drawOam(){if(!ready())return;const h=ctrl&32?16:8,cw=10,ch=h+2,W=16*cw,H=4*ch;
 if(oc.width!=W||oc.height!=H){oc.width=W;oc.height=H}
 const im=ocx.createImageData(W,H),u=new Uint32Array(im.data.buffer);u.fill(0xff2a2a2a);
 for(let i=0;i<64;i++){if(oam[i*4]>=0xef)continue;const x0=(i&15)*cw+1,y0=(i>>4)*ch+1,pl=0x10+(oam[i*4+2]&3)*4;
  for(let y=0;y<h;y++)for(let x=0;x<8;x++){const c=sprPix(i,x,y);u[(y0+y)*W+x0+x]=c?PAL[pram[pl+c]&63]:0xff4a4a4a}}
 ocx.putImageData(im,0,0)}
function selSprite(i){const h=ctrl&32?16:8,tl=oam[i*4+1],at=oam[i*4+2],
  pa=h==8?(ctrl&8?0x1000:0)+tl*16:(tl&1)*0x1000+(tl&0xfe)*16,
  o=mapper==4?mmcChr(pa):mapper==1?m1chr(pa):mapper==90?jyC[pa>>10]+(pa&0x3ff):mapper==5?m5chrS(pa,ctrl&32?0:-1):(mapper==3?chrB<<13:0)+pa;   /* follow the mapper's current bank */
 ed.src=0;ed.ord=1;ed.w=1;ed.h=h>>3;ed.pal='s'+(at&3);
 E('eds').value=0;E('edo').value=1;E('edw').value=1;E('edh').value=ed.h;E('edpl').value=ed.pal;E('ed').open=true;selTile(o>>4)}
oc.onclick=e=>{const r=oc.getBoundingClientRect(),i=Math.min(15,Math.floor((e.clientX-r.left)/r.width*16))+16*Math.min(3,Math.floor((e.clientY-r.top)/r.height*4));
 if(oam[i*4]<0xef)selSprite(i)};
$('#s').addEventListener('click',e=>{if(!E('ed').open||!ready())return;const r=e.target.getBoundingClientRect(),
  x=ovX+(e.clientX-r.left)/r.width*(256-2*ovX)|0,y=ovY+(e.clientY-r.top)/r.height*(240-2*ovY)|0,h=ctrl&32?16:8;
 for(let i=0;i<64;i++){const sy=oam[i*4]+1,ox=oam[i*4+3];
  if(oam[i*4]>=0xef||x<ox||x>=ox+8||y<sy||y>=sy+h)continue;
  if(sprPix(i,x-ox,y-sy)){selSprite(i);msg('Picked sprite #'+i+'.');return}}
 msg('No sprite there. Use the tile sheet to pick background graphics.')});
/* Save ROM */
function saveRom(){if(mapper==20)return msg('This is an FDS game. Use Save disk (.fds) to keep changes.');if(!romBytes)return msg('Load a ROM first.');
 const out=new Uint8Array(romBytes);
 out.set(prg.subarray(0,Math.max(0,Math.min(prg.length,out.length-romPrgOff))),romPrgOff);
 if(!chrRam)out.set(chr.subarray(0,Math.max(0,Math.min(chr.length,out.length-romChrOff))),romChrOff);
 const a=document.createElement('a'),name=romName.replace(/\.nes$/i,'')+'_edited.nes';
 a.href=URL.createObjectURL(new Blob([out],{type:'application/octet-stream'}));a.download=name;document.body.appendChild(a);a.click();
 setTimeout(()=>{URL.revokeObjectURL(a.href);a.remove()},2000);ed.dirty=0;draw();
 msg('Saved '+name+(chrRam?' (this game uses CHR RAM, so only PRG changes are in the file).':'.'))}
/* wiring */
for(const id of['edw','edh'])E(id).innerHTML=[1,2,3,4,5,6,7,8].map(n=>`<option value="${n}">${n}</option>`).join('');
E('edcg').innerHTML=PC.map((c,i)=>`<i data-c="${i}" style="background:${c}" title="$${hx(i,2)}"></i>`).join('');
E('edcg').onclick=e=>{const c=e.target.dataset.c;if(c==null)return;ed.cust[ed.pen]=+c;draw()};
E('edpen').onclick=e=>{const c=e.target.dataset.p;if(c==null)return;ed.pen=+c;paintPen()};
E('eds').onchange=e=>{ed.src=+e.target.value;ed.t=0;ed.page=0;selTile(0)};
E('edw').onchange=e=>{ed.w=+e.target.value;selTile(ed.t)};E('edh').onchange=e=>{ed.h=+e.target.value;selTile(ed.t)};
E('edo').onchange=e=>{ed.ord=+e.target.value;selTile(ed.t)};
E('edpl').onchange=e=>{ed.pal=e.target.value;draw()};E('edg').onchange=draw;
const setPage=n=>{n=Math.max(0,Math.min(np()-1,n));selTile(n*256+(ed.t&255))};
E('edpv').onclick=()=>setPage(ed.page-1);E('ednx').onclick=()=>setPage(ed.page+1);
E('edtools').addEventListener('click',e=>{const b=e.target.closest('button[data-tool]');if(!b)return;ed.tool=+b.dataset.tool;
 for(const x of E('edtools').querySelectorAll('button'))x.classList.toggle('on',x==b)});
E('ed').addEventListener('click',e=>{const b=e.target.closest('button[data-a]');if(b)act(b.dataset.a)});
E('edsave').onclick=saveRom;
E('ed').addEventListener('toggle',()=>{paint();drawOam()});
addEventListener('keydown',e=>{if(!E('ed').open||!(e.ctrlKey||e.metaKey))return;
 if(e.code=='KeyZ'){e.preventDefault();e.shiftKey?redo():undo()}else if(e.code=='KeyY'){e.preventDefault();redo()}});
addEventListener('beforeunload',e=>{if(ed.dirty){e.preventDefault();e.returnValue=''}});
setInterval(()=>{if(!E('ed').open||!ready()||ed.drawing)return;   /* follow the running game: its palette, sprites and (CHR RAM) tiles */
 const live=chrRam&&!ed.src,sig=pram.join()+ctrl;
 if(live)loadPx();if(live||sig!=ed.sig){ed.sig=sig;paint()}drawOam()},400);
function reset(){ed.src=0;ed.page=0;ed.t=0;ed.w=ed.h=1;ed.ord=0;ed.hist=[];ed.redo=[];ed.dirty=0;ed.pal='gray';
 E('eds').value=0;E('edw').value=1;E('edh').value=1;E('edo').value=0;E('edpl').value='gray';
 E('eds').options[0].textContent=chrRam?'CHR RAM (live, not saved)':'CHR (graphics)';
 loadPx();paint();drawOam()}
return{palSync,reset,dirty:()=>ed.dirty,save:saveRom,markDirty:()=>{ed.dirty=1;draw()},refresh:()=>{if(ready())refresh()}}})();

/* ---- Hex editor ----
   Reads and writes the real arrays: PRG, CHR, CPU RAM, cartridge RAM, nametable RAM, OAM and palette RAM.
   ROM edits are saved by Save ROM (shared with the tile editor). Live memory is shown as it changes. */
const HEX=(()=>{
const E=id=>document.getElementById(id);
const h={s:0,off:0,sel:0,cols:innerWidth<600?8:16,pend:-1,hist:[],redo:[],prev:null,hl:false};
const bufOf=s=>[prg,chr,ram,sram,vram,oam,pram][s],buf=()=>bufOf(h.s);
const NAMES=()=>['PRG ROM',chrRam?'CHR RAM (live, not saved)':'CHR ROM','CPU RAM ($0000-$07FF)','Cartridge RAM ($6000-$7FFF)','Nametable RAM (VRAM)','Sprite RAM (OAM)','Palette RAM'];
const hx=(n,l)=>n.toString(16).toUpperCase().padStart(l,'0');
const page=()=>h.cols*16,aw=()=>{const b=buf();return Math.max(4,((b?b.length:1)-1).toString(16).length)};
const esc=c=>c=='<'?'&lt;':c=='>'?'&gt;':c=='&'?'&amp;':c;
const grid=E('hxg'),fv=E('hxv');
function info(){const b=buf();if(!b)return;const a=h.sel,v=b[a];
 E('hxi').textContent=NAMES()[h.s].split(' (')[0]+' offset $'+hx(a,aw())+' = $'+hx(v,2)+'  ('+v+', %'+v.toString(2).padStart(8,'0')+(v>31&&v<127?", '"+String.fromCharCode(v)+"'":'')+')'
  +(a+1<b.length?'   16-bit little-endian: $'+hx(v|b[a+1]<<8,4):'')}
function note(){const m=[ 'Edits change the game\'s code and data. Save ROM writes them into a copy, and Reset runs them.',
  chrRam?'This game draws from CHR RAM, so edits are live only and cannot be saved.':'Edits show in the game at once and are saved by Save ROM.',
  'Live memory: edits take effect immediately and are not part of the ROM. Use save states to keep them.',
  'Live memory: edits take effect immediately and are not part of the ROM.',
  'Live memory: edits take effect immediately and are not part of the ROM.',
  'Live memory: edits take effect immediately and are not part of the ROM.',
  'Live memory: edits take effect immediately and are not part of the ROM.'][h.s];
 E('hxn').textContent=m+(EDITOR.dirty()?' Unsaved ROM edits.':'')}
function render(chg){const b=buf();
 if(!b){grid.textContent='Load a .nes ROM to browse its bytes.';E('hxi').textContent='';return}
 const n=b.length,cols=h.cols,w=aw();let o='';
 for(let r=0;r<16;r++){const a=h.off+r*cols;if(a>=n)break;let asc='';o+='<div class="hxr"><b>'+hx(a,w)+'</b>';
  for(let c=0;c<cols;c++){const i=a+c;if(i>=n){o+='<i class="e">&nbsp;&nbsp;</i>';continue}
   const v=b[i],t=i==h.sel&&h.pend>=0?hx(h.pend,1)+'_':hx(v,2);
   o+='<i data-a="'+i+'"'+(i==h.sel?' class="sel"':chg&&chg.has(i)?' class="chg"':'')+'>'+t+'</i>';
   asc+=v>31&&v<127?esc(String.fromCharCode(v)):'.'}
  o+='<span>'+asc+'</span></div>'}
 grid.innerHTML=o;h.prev=b.slice(h.off,h.off+page());info();note();
 const sl=E('hxsl');sl.max=Math.max(0,Math.ceil(n/page())-1);sl.value=h.off/page()}
function syncField(){const b=buf();if(b)fv.value=hx(b[h.sel],2)}
function select(a){const b=buf();if(!b)return;a=Math.max(0,Math.min(b.length-1,a));h.sel=a;h.pend=-1;
 if(a<h.off||a>=h.off+page())h.off=Math.floor(a/page())*page();render();syncField()}
function put(s,a,v){bufOf(s)[a]=v;if(s==0||(s==1&&!chrRam))EDITOR.markDirty();if(s<2)EDITOR.refresh()}
function write(a,v){const b=buf();if(b[a]==v)return;h.hist.push({s:h.s,a,o:b[a],n:v});if(h.hist.length>500)h.hist.shift();h.redo.length=0;put(h.s,a,v)}
function setSrc(s){h.s=s;h.off=0;h.sel=0;h.pend=-1;E('hxs').value=s;render();syncField()}
function undo(){const i=h.hist.pop();if(!i)return;put(i.s,i.a,i.o);h.redo.push(i);if(h.s!=i.s)setSrc(i.s);select(i.a)}
function redo(){const i=h.redo.pop();if(!i)return;put(i.s,i.a,i.n);h.hist.push(i);if(h.s!=i.s)setSrc(i.s);select(i.a)}
function find(){let tok=E('hxf').value.trim().split(/[\s,]+/).filter(Boolean);if(!tok.length)return;
 if(tok.length==1&&/^[0-9a-f]{4,}$/i.test(tok[0])&&tok[0].length%2==0)tok=tok[0].match(/../g);
 const pat=[];for(const k of tok){if(k=='??'||k=='?')pat.push(-1);else if(/^[0-9a-f]{1,2}$/i.test(k))pat.push(parseInt(k,16));else return msg('Find: use hex bytes such as A9 80 ?? 4C (?? matches any byte).')}
 const b=buf();if(!b)return;const n=b.length,m=pat.length;
 for(let k=1;k<=n;k++){const s0=(h.sel+k)%n;if(s0+m>n)continue;let ok=1;for(let j=0;j<m;j++)if(pat[j]>=0&&b[s0+j]!=pat[j]){ok=0;break}
  if(ok){select(s0);return msg('Found at $'+hx(s0,aw())+'.')}}
 msg('Not found.')}
function go(){const t=E('hxgo').value.trim().replace(/^\$|^0x/i,'');if(!/^[0-9a-f]+$/i.test(t))return msg('Go to: type a hex offset such as 8000.');select(parseInt(t,16))}
/* wiring */
E('hxs').innerHTML=NAMES().map((n,i)=>`<option value="${i}">${n}</option>`).join('');E('hxc').value=h.cols;
E('hxs').onchange=e=>setSrc(+e.target.value);
E('hxc').onchange=e=>{h.cols=+e.target.value;h.off=Math.floor(h.sel/page())*page();render()};
E('hxpv').onclick=()=>{const b=buf();if(b){h.off=Math.max(0,h.off-page());render()}};
E('hxnx').onclick=()=>{const b=buf();if(b&&h.off+page()<b.length){h.off+=page();render()}};
E('hxsl').oninput=e=>{h.off=+e.target.value*page();render()};
E('hxu').onclick=undo;E('hxr').onclick=redo;E('hxgb').onclick=go;E('hxfb').onclick=find;E('hxsave').onclick=EDITOR.save;
E('hxgo').addEventListener('keydown',e=>{if(e.key=='Enter')go()});E('hxf').addEventListener('keydown',e=>{if(e.key=='Enter')find()});
grid.addEventListener('click',e=>{const i=e.target.closest('i[data-a]');if(i)select(+i.dataset.a)});
fv.addEventListener('input',()=>{if(/^[0-9a-f]{2}$/i.test(fv.value)){write(h.sel,parseInt(fv.value,16));select(h.sel+1);fv.select()}});   /* two digits writes, then moves on */
fv.addEventListener('keydown',e=>{if(e.key=='Enter'&&/^[0-9a-f]{1,2}$/i.test(fv.value)){write(h.sel,parseInt(fv.value,16));select(h.sel);fv.select()}});
grid.addEventListener('keydown',e=>{if(e.key=='Tab')return;e.stopPropagation();   /* typing here must not press game buttons */
 const b=buf();if(!b)return;
 if((e.ctrlKey||e.metaKey)&&(e.code=='KeyZ'||e.code=='KeyY')){e.preventDefault();(e.code=='KeyY'||e.shiftKey)?redo():undo();return}
 if(e.ctrlKey||e.metaKey||e.altKey)return;
 const k=e.key;let d=null;
 if(/^[0-9a-f]$/i.test(k)){e.preventDefault();const g=parseInt(k,16);
  if(h.pend<0){h.pend=g;render()}else{write(h.sel,h.pend<<4|g);select(h.sel+1)}return}
 if(k=='ArrowLeft')d=-1;else if(k=='ArrowRight')d=1;else if(k=='ArrowUp')d=-h.cols;else if(k=='ArrowDown')d=h.cols;
 else if(k=='PageUp')d=-page();else if(k=='PageDown')d=page();else if(k=='Home')d=-h.sel;else if(k=='End')d=b.length;
 else if(k=='Escape'){h.pend=-1;render();return}
 if(d!=null){e.preventDefault();select(h.sel+d)}});
E('hx').addEventListener('keydown',e=>{if(e.target.matches('input,select'))e.stopPropagation()});
E('hx').addEventListener('toggle',()=>{render();syncField()});
setInterval(()=>{if(!E('hx').open)return;const b=buf();if(!b)return;   /* follow live memory; changed bytes turn yellow for a moment */
 const cur=b.subarray(h.off,Math.min(b.length,h.off+page())),chg=new Set();
 if(h.prev&&h.prev.length==cur.length)for(let i=0;i<cur.length;i++)if(cur[i]!=h.prev[i])chg.add(h.off+i);
 if(chg.size||h.hl){h.hl=chg.size>0;render(chg)}},250);
function reset(){h.hist=[];h.redo=[];E('hxs').innerHTML=NAMES().map((n,i)=>`<option value="${i}">${n}</option>`).join('');setSrc(0)}
return{reset}})();

/* ---- Palettes ----
   PAL (the 64 colours the renderer and the editors use) is changed in place, so nothing else needs to know about presets.
   Presets are copied from FCEUX (its default palette, Vs. System palettes and NTSC generator) and Mesen (its built-in list,
   several by FirebrandX). A preset can be edited, which turns it into the "Custom" palette; .pal files can be loaded and saved. */
const PALS=(()=>{
const E=id=>document.getElementById(id),hx6=n=>n.toString(16).toUpperCase().padStart(6,'0'),
 pk=n=>0xFF000000|(n&255)<<16|(n>>8&255)<<8|n>>16,unpack=s=>s.match(/.{6}/g).map(h=>parseInt(h,16));
const ORIG=PAL.map(p=>(p&255)<<16|(p>>8&255)<<8|p>>16);
const GROUPS=[
  ['FCEUX',[['fceux','FCEUX default','75757524188E0000AA45009E8E0075AA0010A600007D0800412C00004500005100003C14183C5D000000000000000000BEBEBE0071EF2038EF8200F3BE00BEE70059DB2800CB4D0C8A710000960000AA0000923800828A000000000000000000FFFFFF3CBEFF5D96FFCF8AFFF779FFFF75B6FF7561FF9A38F3BE3C82D3104DDF4959FB9A00EBDB797979000000000000FFFFFFAAE7FFC7D7FFD7CBFFFFC7FFFFC7DBFFBEB2FFDBAAFFE7A2E3FFA2AAF3BEB2FFCF9EFFF3C7C7C7000000000000'],
   ['ntsc','FCEUX NTSC (generated, adjustable)'],
   ['vs1','FCEUX Vs. RP2C04-0001','FFC7DB418AFFDB28005D96FF00828A004500000000E70059FFFFFF757575FF9A38AA00108E0075FF9A38412C00FFFFFF3CBEFF00000000000082D3109EFFF3C7D7FFFFBEB22038EF00000059FB9A000000000000FFFFFFBEBEBEF779FF24188E000000AAE7FF0000004DDF4900EBDB183C5D0000000000000000007D0800FFC7FFA600008200F30000AAFF7561000000000000009600BEBEBE005100E3FFA2000000FFDBAACB4D0C0000000071EF004500000000E3FFA2FF75B68A7100000000'],
   ['vs2','FCEUX Vs. RP2C04-0002','000000FF9A388A7100000000AAF3BEFF75B6000000AAE7FFDB28008200F3FFE7A2FFC7FFFFFFFF418AFF000000003C140000003CBEFFA6000000000000923882D3100000005D96FF000000F779FF00000059FB9A000000412C0000000045009E000000FFBEB2FF7561D7CBFF0071EF000000BEBEBE0000AABE00BE0000007575750045002038EF000000FFDBAAFFFFFF0000000000004DDF49CB4D0C183C5D24188EE7005900960000000000EBDB7D0800FFDBAA000000AA0010005100757575'],
   ['vs3','FCEUX Vs. RP2C04-0003','45009E00000000000075757500AA00FFFFFFAAE7FF00450024188E000000FFBEB2412C00E70059000000000000FFFFFF5D96FF00828A0000002038EF0096008A7100CB4D0C0092387575750000000000000000AADB2800A60000000000FFC7DB418AFF000000000000FFDBAA000000FF9A38FF7561FFFFFF82D3100000003CBEFFF779FF0071EF00000000000000000000EBDB0000000000000000007D08004DDF49F3BE3C000000005100000000C7D7FFFFDBAA8200F3000000000000183C5D'],
   ['vs4','FCEUX Vs. RP2C05-004','8A710000000000828AF3BE3C00000000000024188ECB4D0CBEBEBE0000004DDF49000000FFBEB2FFDBAA00AA00000000FF75B60000002038EF000000000000000000000000FF75610000000000005D96FF009600000000000000AAF3BE3CBEFFAA00100051007D08000000AA8200F3000000757575E70059183C5D0000000071EF000000000000FFE7A2000000000000000000000000412C00DB2800000000000000FFFFFF9EFFF3000000FF9A38000000AAE7FF82D310000000FFFFFF004500']]],
  ['Mesen',[['mesen','Mesen default','666666002A881412A73B00A45C007E6E00406C0600561D003335000B4800005200004F0800404D000000000000000000ADADAD155FD94240FF7527FEA01ACCB71E7BB53120994E006B6D003887000C9300008F32007C8D000000000000000000FFFEFF64B0FF9290FFC676FFF36AFFFE6ECCFE8170EA9E22BCBE0088D8005CE43045E08248CDDE4F4F4F000000000000FFFEFFC0DFFFD3D2FFE8C8FFFBC2FFFEC4EAFECCC5F7D8A5E4E594CFEF96BDF4ABB3F3CCB5EBF2B8B8B8000000000000'],
   ['comp','Composite Direct (FirebrandX)','65656500127D18008E36008256005D5A00184F05003819001D3100003D00004100003B17002E55000000000000000000AFAFAF194EC8472FE36B1FD7931BAE9E1A5E9932007B4B005B6700267A00008200007A3E006E8A000000000000000000FFFFFF64A9FF8E89FFB676FFE06FFFEF6CC4F0806AD8982CB9B40A83CB0C5BD63F4AD17E4DC7CB4C4C4C000000000000FFFFFFC7E5FFD9D9FFE9D1FFF9CEFFFFCCF1FFD4CBF8DFB1EDEAA4D6F4A4C5F8B8BEF6D3BFF1F1B9B9B9000000000000'],
   ['classic','NES Classic (FirebrandX)','60615F0000831D019534087551055E56000F4C0700372308203A0B0F4B0E194C1602421E023154000000000000000000A9AAA8104BBF4712D86300CA8800A9930B468A2D046F52065C71141B8D12199509178448206B8E000000000000000000FBFBFB6699F88974F9AB58F8D557EFDE5FA9DC7F59C7A224A7BE0375D70360E34F3CD68D56C9CC414240000000000000FBFBFBBED4FAC9C7F9D7BEFAE8B8F9F5BAE5F3CAC2DFCDA7D9E09CC9EB9EC0EDB8B5F4C7B9EAE9ABABAB000000000000'],
   ['nesrgb','Nestopia RGB','6D6D6D0024920000DB6D49DB92006DB6006DB624009249006D4900244900006D24009200004949000000000000000000B6B6B6006DDB0049FF9200FFB600FFFF0092FF0000DB6D00926D0024920000920000B66D009292242424000000000000FFFFFF6DB6FF9292FFDB6DFFFF00FFFF6DFFFF9200FFB600DBDB006DDB0000FF0049FFDB00FFFF494949000000000000FFFFFFB6DBFFDBB6FFFFB6FFFF92FFFFB6B6FFDB92FFFF49FFFF6DB6FF4992FF6D49FFDB92DBFF929292000000000000'],
   ['hw','Original Hardware (FirebrandX)','6A6D6A00127D1E008A3B007D56005D5A00184F0D00381E00203100003D00004000003B1E002E55000000000000000000B9BCB9194EC8472FE3751FD7931EAD9E245E9638007B50005B6700267A00007F00007842006E8A000000000000000000FFFFFF69AEFF9798FFB687FFE278FFF279C7F58F6FDDA932BCB70D88D01560DB494FD68750CACE515451000000000000FFFFFFCCEAFFDEE2FFEEDAFFFAD7FDFDD7F6FDDCD0FAE8B6F2F1A9DBFBA9CAFFBDC3FBD8C4F6F6BEC1BE000000000000'],
   ['pvm','PVM Style (FirebrandX)','69696400177428007D3E006D5600575E0013531A003B24002A3000143A00003F00003B1E003050000000000000000000B9B9B41453B94D2CDA7A1EC898189C9D2344A03E008D5500656D002C7900008100007D4200788A000000000000000000FFFFFF69A8FF9A96FFC28AFAEA7DFAF387B4F1986CE6B327D7C80590DF0764E53C45E27D48D5D94B4B46000000000000FFFFFFD2EAFFE2E2FFF2D8FFF8D2FFF8D9EAFADEB9F9E89BF3F28CD3FA91B8FCA8AEFACACAF3F3BEBEB9000000000000'],
   ['sony','Sony CXA2025AS','58585800238C00139B2D05855D00527A00177A08005F1800352A00093900003F00003C2200325D000000000000000000A1A1A10053EE153CFE6028E4A91D98D41E41D22C00AA44006C5E002D7300007D060078520069A9000000000000000000FFFFFF1FA5FE5E89FEB572FEFE65F6FE6790FE773CFE9308C4B20079CA103AD54A11D1A406BFFE424242000000000000FFFFFFA0D9FEBDCCFEE1C2FEFEBCFBFEBDD0FEC5A9FED18EE9DE86C7E992A8EEB095ECD991E4FEACACAC000000000000'],
   ['unsat','Unsaturated v6 (FirebrandX)','6B6B6B001E871F0B963B0C87590D615E0528551100461B003032000A4800004E00004619003A58000000000000000000B2B2B21A53D14835EE7123EC9A1EB7A51E62A52D19874B00676900298400038B00008240007891000000000000000000FFFFFF63ADFD908AFEB977FCE771FEF76FC9F5836ADD9C29BDB80784D1075BDC3B48D77D48CCCE555555000000000000FFFFFFC4E3FED7D5FEE6CDFEF9CAFEFEC9F0FED1C7F7DCACE8E89CD1F29DBFF4B1B7F5CDB7F0EEBEBEBE000000000000'],
   ['yuv','YUV v3 (FirebrandX)','666666002A881412A73B00A45C007E6E00406C0700561D003335000C4800005200004C18003E5B000000000000000000ADADAD155FD94240FF7527FEA01ACCB71E7BB53120994E006B6D003887000D9300008C47007AA0000000000000000000FFFFFF64B0FF9290FFC676FFF26AFFFF6ECCFF8170EA9E22BCBE0088D8005CE43045E08248CDDE4F4F4F000000000000FFFFFFC0DFFFD3D2FFE8C8FFFAC2FFFFC4EAFFCCC5F7D8A5E4E594CFEF96BDF4ABB3F3CCB5EBF2B8B8B8000000000000']]]];
const PH={};for(const[,items]of GROUPS)for(const[pid,,h]of items)if(h)PH[pid]=h;
/* FCEUX's own NTSC palette generator (from Kevin Horton's QBasic one). FCEUX defaults: tint 56, hue 72. */
function ntsc(tint,hue){const cols=[0,24,21,18,15,12,9,6,3,0,33,30,27,0,0,0],br1=[6,9,12,12],br2=[.29,.45,.73,.9],br3=[0,.24,.47,.77],o=[],
 c=v=>Math.max(0,Math.min(255,Math.trunc(v*256)));
 for(let x=0;x<4;x++)for(let z=0;z<16;z++){let s=tint/128,l=br2[x];if(z==0){s=0;l=br1[x]/12}if(z>=13){s=l=0;if(z==13)l=br3[x]}
  const th=Math.PI*((cols[z]*10+hue/2+300)/180),sn=Math.sin(th),cs=Math.cos(th);
  o[x*16+z]=c(l+s*sn)<<16|c(l-27/53*s*sn+10/53*s*cs)<<8|c(l-s*cs)}
 return o}
let id='hw',cur=ORIG.slice(),custom=null,tint=56,hue=72,sel=-1;
const sv=(k,v)=>{try{localStorage.setItem('flipnes:'+k,v)}catch(e){}},ld=k=>{try{return localStorage.getItem('flipnes:'+k)}catch(e){return null}};
const sl=E('pls');
sl.innerHTML='<option value="orig">FlipNES original</option>'+GROUPS.map(([g,items])=>`<optgroup label="${g}">`+items.map(([i,n])=>`<option value="${i}">${n}</option>`).join('')+'</optgroup>').join('')+'<option value="custom">Custom</option>';
function paintGrid(){E('plg').innerHTML=cur.map((n,i)=>`<i data-i="${i}" class="${i==sel?'on':''}" style="background:#${hx6(n)}" title="$${i.toString(16).toUpperCase().padStart(2,'0')}  #${hx6(n)}"></i>`).join('')}
function paintSel(){const f=E('plc'),x=E('plx');f.disabled=x.disabled=sel<0;
 if(sel>=0){f.value='#'+hx6(cur[sel]).toLowerCase();x.value='#'+hx6(cur[sel]);E('pli').textContent='Colour $'+sel.toString(16).toUpperCase().padStart(2,'0')+' selected.'}}
function apply(){for(let i=0;i<64;i++)PAL[i]=pk(cur[i]);EDITOR.palSync();repaintScreen();paintGrid();paintSel()}
function ui(){sl.value=id;E('plnt').hidden=id!='ntsc';E('plt').value=tint;E('plh').value=hue;E('plnv').textContent='Tint '+tint+', hue '+hue}
function choose(n,save=true){id=n;
 if(n=='ntsc')cur=ntsc(tint,hue);
 else if(n=='custom'){if(!custom)custom=cur.slice();cur=custom.slice()}
 else cur=n=='orig'?ORIG.slice():unpack(PH[n]);
 ui();apply();if(save)sv('pal',n)}
function setColour(i,n){cur[i]=n&0xFFFFFF;if(id!='custom'){id='custom';ui();sv('pal','custom')}
 custom=cur.slice();sv('palc',custom.map(hx6).join(''));apply()}
function setAll(arr){cur=arr.slice(0,64);custom=cur.slice();sv('palc',custom.map(hx6).join(''));id='custom';sv('pal','custom');ui();sel=-1;apply()}
sl.onchange=()=>choose(sl.value);
for(const k of['plt','plh'])E(k).oninput=()=>{tint=+E('plt').value;hue=+E('plh').value;if(id!='ntsc')return;
 cur=ntsc(tint,hue);E('plnv').textContent='Tint '+tint+', hue '+hue;sv('palt',tint+','+hue);apply()};
E('plg').onclick=e=>{const i=e.target.dataset.i;if(i==null)return;sel=+i;paintGrid();paintSel()};
E('plc').oninput=e=>{if(sel>=0)setColour(sel,parseInt(e.target.value.slice(1),16))};
E('plx').onchange=e=>{const m=/^#?([0-9a-f]{6})$/i.exec(e.target.value.trim());if(m&&sel>=0)setColour(sel,parseInt(m[1],16));else paintSel()};
E('plrs').onclick=()=>{custom=null;sv('palc','');if(id=='custom')choose('hw');E('pli').textContent='Custom palette cleared.'};
E('plsv').onclick=()=>{const o=new Uint8Array(192);cur.forEach((n,i)=>{o[i*3]=n>>16&255;o[i*3+1]=n>>8&255;o[i*3+2]=n&255});
 const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([o],{type:'application/octet-stream'}));a.download='flipnes.pal';document.body.appendChild(a);a.click();
 setTimeout(()=>{URL.revokeObjectURL(a.href);a.remove()},1000)};
E('plf').onchange=e=>{const f=e.target.files[0];e.target.value='';if(!f)return;
 f.arrayBuffer().then(b=>{const d=new Uint8Array(b);let arr=null;
  if(d.length==192||d.length==1536){arr=[];for(let i=0;i<64;i++)arr.push(d[i*3]<<16|d[i*3+1]<<8|d[i*3+2])}
  else{const m=new TextDecoder().decode(d).match(/(?:#|0x|\b)[0-9a-f]{6}\b/gi);if(m&&m.length>=64)arr=m.slice(0,64).map(h=>parseInt(h.replace(/^(#|0x)/i,''),16))}
  if(!arr)return E('pli').textContent='Could not read '+f.name+'. Expected a .pal file (192 or 1536 bytes) or a text file with 64 hex colours.';
  setAll(arr);E('pli').textContent='Loaded '+f.name+' as the Custom palette.'})};
/* the sliders and swatches sit in a panel, so keep typing there from reaching the game keys */
E('pe').addEventListener('keydown',e=>{if(e.target.matches('input,select'))e.stopPropagation()});
/* restore the last choice */
{const c=ld('palc');if(c&&/^[0-9A-Fa-f]{384}$/.test(c))custom=unpack(c);
 const t=(ld('palt')||'').split(',').map(Number);if(t.length==2&&t[0]>=0&&t[0]<=128&&t[1]>=0&&t[1]<=128){tint=t[0];hue=t[1]}
 const p=ld('pal');if(p&&[...sl.options].some(o=>o.value==p)&&!(p=='custom'&&!custom))choose(p,false);else choose('hw',false)}
return{choose}})();

/* ---- Cheats: Game Genie and hex codes, kept per game in localStorage ---- */
const CHEATS=(()=>{
 const E=i=>document.getElementById(i),GG='APZLGITYEOXUKSVN',HEX=/^([0-9a-f]{4})(?:\?([0-9a-f]{2}))?[:=\s]\s*([0-9a-f]{2})(?:\?([0-9a-f]{2}))?(?=\s|$)/i;
 const h2=n=>n.toString(16).toUpperCase().padStart(2,'0'),h4=n=>n.toString(16).toUpperCase().padStart(4,'0');
 let list=[];
 const key=()=>'flipnes:cheats:'+romId;
 /* Returns {k,a,v,c,len} (len = characters used), or {err}. */
 function parse(line){
  let m=HEX.exec(line);
  if(m){const a=parseInt(m[1],16),v=parseInt(m[3],16);
   if(m[2]!=null&&m[4]!=null)return{err:'a hex code can have only one compare value'};
   const c=m[2]!=null?parseInt(m[2],16):m[4]!=null?parseInt(m[4],16):-1;
   if(!(a<0x2000||a>=0x6000))return{err:'$'+h4(a)+' is not RAM ($0000-$1FFF), save RAM ($6000-$7FFF) or ROM ($8000-$FFFF)'};
   return{k:'hex',a,v,c,len:m[0].length}}
  m=/^[a-z-]+/i.exec(line);
  const w=m?m[0].replace(/-/g,'').toUpperCase():'';
  if(!w||w.length!=6&&w.length!=8)return{err:'not a Game Genie code (6 or 8 letters) or a hex code (AAAA:VV)'};
  const n=[];for(const ch of w){const i=GG.indexOf(ch);if(i<0)return{err:'"'+ch+'" is not a Game Genie letter. They are A P Z L G I T Y E O X U K S V N'};n.push(i)}
  const a=0x8000|(n[3]&7)<<12|(n[5]&7)<<8|(n[4]&8)<<8|(n[2]&7)<<4|(n[1]&8)<<4|n[4]&7|n[3]&8;
  if(w.length==6)return{k:'gg',a,v:(n[1]&7)<<4|(n[0]&8)<<4|n[0]&7|n[5]&8,c:-1,len:m[0].length};
  return{k:'gg',a,v:(n[1]&7)<<4|(n[0]&8)<<4|n[0]&7|n[7]&8,c:(n[7]&7)<<4|(n[6]&8)<<4|n[6]&7|n[5]&8,len:m[0].length}}
 function rebuild(){
  chtV.fill(-1);chtC.fill(-1);chtRam=[];chtN=0;
  for(const c of list){if(!c.on)continue;
   if(c.a>=0x8000){chtV[c.a-0x8000]=c.v;chtC[c.a-0x8000]=c.c;chtN++}else chtRam.push({a:c.a,v:c.v,c:c.c})}}
 function save(){if(typeof romId=='undefined'||!romId)return;
  try{if(list.length)localStorage.setItem(key(),JSON.stringify(list.map(c=>({t:c.t,n:c.n,on:c.on}))));else localStorage.removeItem(key())}catch(e){}}
 function desc(c){return(c.k=='gg'?'Game Genie':'Hex')+': $'+h4(c.a)+' = $'+h2(c.v)+(c.c>=0?' if it is $'+h2(c.c):'')+(c.a>=0x8000?' (ROM read)':c.a<0x2000?' (RAM)':' (save RAM)')}
 function paint(){
  const box=E('chl');box.textContent='';
  list.forEach((c,i)=>{
   const r=document.createElement('div');r.className='chr';
   const cb=document.createElement('input');cb.type='checkbox';cb.checked=c.on;cb.setAttribute('aria-label','Turn on '+c.t);
   cb.onchange=()=>{c.on=cb.checked;rebuild();save()};
   const code=document.createElement('code');code.textContent=c.t;
   const d=document.createElement('span');d.className='cd';d.textContent=(c.n?c.n+' - ':'')+desc(c);
   const x=document.createElement('button');x.textContent='Remove';x.setAttribute('aria-label','Remove '+c.t);
   x.onclick=()=>{list.splice(i,1);rebuild();save();paint()};
   r.append(cb,code,d,x);box.append(r)});
  E('chclr').disabled=!list.length}
 function add(){
  if(!running){E('chn').textContent='Load a ROM first. Codes are kept for each game.';return}
  const lines=E('chin').value.split(/\r?\n/).map(l=>l.trim()).filter(Boolean),bad=[];let ok=0;
  for(const l of lines){const r=parse(l);
   if(r.err){bad.push(l.slice(0,24)+': '+r.err);continue}
   const name=l.slice(r.len).trim(),text=l.slice(0,r.len).trim().toUpperCase();
   if(list.some(c=>c.t==text&&c.k==r.k&&c.a==r.a&&c.v==r.v&&c.c==r.c)){bad.push(text+': already in the list');continue}
   list.push({t:text,n:name,on:true,k:r.k,a:r.a,v:r.v,c:r.c});ok++}
  rebuild();save();paint();
  E('chn').textContent=(ok?ok+' code'+(ok>1?'s':'')+' added and switched on.':'')+(bad.length?(ok?' ':'')+'Not added - '+bad.join('; ')+'.':'');
  if(!bad.length)E('chin').value=''}
 function reload(){
  list=[];
  try{const j=JSON.parse(localStorage.getItem(key())||'[]');
   for(const e of j){const r=parse(String(e.t||''));if(!r.err)list.push({t:String(e.t).toUpperCase(),n:String(e.n||''),on:e.on!==false,k:r.k,a:r.a,v:r.v,c:r.c})}}catch(e){}
  rebuild();paint();E('chn').textContent=list.length?list.length+' saved code'+(list.length>1?'s':'')+' for this game.':''}
 E('chadd').onclick=add;
 E('chclr').onclick=()=>{if(list.length&&confirm('Remove all '+list.length+' cheat codes for this game?')){list=[];rebuild();save();paint();E('chn').textContent='All codes removed.'}};
 /* typing a code must not press game buttons (X and Z are both A/B keys and Game Genie letters) */
 E('ch').addEventListener('keydown',e=>{if(e.target.matches('input,select,textarea'))e.stopPropagation()});
 paint();
 return{reload}})();
refreshSlots();
})();
