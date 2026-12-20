// Included by nes_core.cpp. APU, expansion audio and the per-CPU-cycle tick, ported from FlipNES v1.95.
namespace nes {

// Bitcrush (the original's mkCrush): samples are held for 'ratio' output samples and rounded to 'bits' bits.
static inline double jsRound(double x) { return std::floor(x + 0.5); }
struct Crush { double ratio = 4, acc = 0, hold = 0; int bits = 5; void set(double r, int b) { ratio = std::max(1.0, r); bits = b; } double one(double x) { acc += 1; if (acc >= ratio) { acc -= ratio; double L = (double)(1 << (bits - 1)); hold = std::floor(x * L + 0.5) / L; } return hold; } };
static Crush apuC;
static const double CR_RATE = 11025; static const int CR_BITS = 5;

static void aflush() { if (!oi) return; if (hooks.audio) hooks.audio(obuf, oi); oi = 0; }
void audioClear() { oi = 0; }

static void apuInit() {
    cyc = 0; dmcReq = dmcDly = 0;
    P[0] = Chan(); P[1] = Chan(); T = Chan(); N = Chan(); P[0].i = 0; P[1].i = 1; N.per = NP_[0];
    D = Dmc{}; D.rate = DR_[0]; D.addr = 0xc000; D.len = 1; D.ca = 0xc000; D.buf = -1; D.bits = 8; D.sil = 1;
    fc = fm = odd_ = 0; ph = 0; sm = 0; sn = 0; fIrq = fInh = 0; fDly = fNew = 0; fAck = 0; fClr = 0;
}
static int swT(Chan& c) { if (!swOn) return c.tp; int d = c.tp >> c.ss; return c.sn ? c.tp - d - (c.i ? 0 : 1) : c.tp + d; }
static void apuW(int a, int d) {
    if (a == 0x4015) {
        P[0].en = d & 1; P[1].en = d >> 1 & 1; T.en = d >> 2 & 1; N.en = d >> 3 & 1;
        for (auto* c : ch) if (!c->en) c->len = 0;
        D.irq = 0; D.en = d >> 4 & 1;
        if (!D.en) D.disAt = cyc + 4; else { D.disAt = 0; D.dsb = 0; if (!D.cl) { D.ca = D.addr; D.cl = D.len; dmcDly = (cyc & 1) ? 4 : 3; } }
        return;
    }
    if (a == 0x4017) { fNew = d >> 7; fInh = d >> 6 & 1; if (fInh) { fIrq = 0; fClr = 0; } fDly = (cyc & 1) ? 4 : 3; return; }
    int i = (a - 0x4000) >> 2, r = a & 3;
    if (i == 4) {
        if (r == 0) { D.loop = d >> 6 & 1; D.ie = d >> 7 & 1; if (!D.ie) D.irq = 0; D.ri = d & 15; D.rate = DR_[D.ri]; }
        else if (r == 1) D.out = d & 127; else if (r == 2) D.addr = 0xc000 + d * 64; else D.len = d * 16 + 1;
        return;
    }
    Chan& c = *ch[i];
    if (r == 0) { if (i == 2) { c.ctrl = d >> 7; c.halt = c.ctrl; c.lr = d & 127; } else { c.halt = d >> 5 & 1; c.cst = d >> 4 & 1; c.vol = d & 15; if (i < 2) c.duty = d >> 6; } }
    else if (r == 1) { if (i < 2) { c.sw = d >> 7; c.sp = d >> 4 & 7; c.sn = d >> 3 & 1; c.ss = d & 7; c.sr = 1; } }
    else if (r == 2) { if (i == 3) { c.mode = d >> 7; c.pi = d & 15; c.per = NP_[c.pi]; } else c.tp = (c.tp & 0x700) | d; }
    else { if (i != 3) c.tp = (c.tp & 255) | (d & 7) << 8; if (c.en) c.len = LEN[d >> 3]; c.estart = 1; if (i == 2) c.lrel = 1; if (i < 2) c.seq = 0; c.trig = 1; }
}
static void qf() {
    Chan* e3[3] = {&P[0], &P[1], &N};
    for (auto* c : e3) { if (c->estart) { c->estart = 0; c->env = 15; c->ediv = c->vol; } else if (c->ediv == 0) { c->ediv = c->vol; if (c->env > 0) c->env--; else if (c->halt) c->env = 15; } else c->ediv--; }
    if (T.lrel) T.lin = T.lr; else if (T.lin > 0) T.lin--; if (!T.ctrl) T.lrel = 0;
}
static void hf() {
    for (auto* c : ch) if (!c->halt && c->len > 0) c->len--;
    for (int k = 0; k < 2; k++) { Chan& c = P[k]; int tt = swT(c); if (swOn && c.sd == 0 && c.sw && c.ss && c.tp >= 8 && tt <= 0x7ff) c.tp = tt; if (c.sd == 0 || c.sr) { c.sd = c.sp; c.sr = 0; } else c.sd--; }
}
static void dstep() {
    if (!D.sil) { if (D.shift & 1) { if (D.out < 126) D.out += 2; } else if (D.out > 1) D.out -= 2; D.shift >>= 1; }
    if (--D.bits == 0) { D.bits = 8; if (D.buf >= 0) { D.shift = D.buf; D.buf = -1; D.sil = 0; } else D.sil = 1; }
}
static int effD(Chan& c) { return dov[c.i] < 0 ? c.duty : dov[c.i]; }
static int pv(Chan& c) { return (c.len && (DUTY[effD(c)] >> (7 - c.seq) & 1) && c.tp >= 8 && swT(c) <= 0x7ff) ? (c.cst ? c.vol : c.env) : 0; }
static double eLastV = 0;
static void atick() {
    icN = nmi; icI = (irq || ((fIrq || fAck) && !fInh) || D.irq) ? 1 : 0; fAck = 0;
    if (fClr && ((cyc + 1) & 1)) { fClr = 0; fIrq = 0; }
    pdot += DOT;
    if (tas && tas->hi >= 0 && tas->armed && pdot >= tas->hAt) tasHalf();
    if (mmcAt >= 0 && pdot >= mmcAt) { mmcAt = -1; if (mask & 24) mmcClk(); }
    if (bySpr) { if (pdot >= evNext) { oaEv = oa; evNext += 341; } if (pdot >= rstNext) { rstNext += 341; if (rendNow()) oa = 0; } }
    if (!nSet && pdot >= 82182) { nSet = 1; nOc = 1; if (ctrl & 128) nmi = 1; }
    if (hit >= 0 && pdot >= hit + 1) { s0 = 1; hit = -1; }
    if (!vSetD && pdot >= 82183) { vSetD = 1; vbl = 1; }
    if (!sfD && pdot >= (SL - 1) * 341 + .5) { sfD = 1; s0 = 0; ovf = 0; }
    if (nOc && pdot >= (SL - 1) * 341 + 1) nOc = 0;
    if (!vClrD && pdot >= (SL - 1) * 341 + 2) { vClrD = 1; vbl = 0; nOc = 0; }
    cyc++;
    if (mapper == 20) faClock();
    if (gCycOn) gCycle();
    if (epOn) { epAc += epR; while (epAc >= 1) { epAc--; epM += epGen(); epN++; } }
    if (fDly && --fDly == 0) { fm = fNew; fc = 0; if (fm) { qf(); hf(); } } else fc++;
    if (fc == F0 || fc == F2) qf();
    else if (fc == F1) { qf(); hf(); }
    else if (fc == F3 && !fm) { qf(); hf(); fIrq = 1; }
    else if (fc == F4 && fm) { qf(); hf(); }
    else if (fc == (fm ? F4 : F3) + 1) { if (!fm) fIrq = fInh ? 0 : 1; fc = 0; }
    else if (fc == F3 - 1 && !fm) fIrq = 1;
    odd_ ^= 1;
    if (odd_) for (int i = 0; i < 2; i++) { Chan& c = P[i]; if (c.tm == 0) { c.tm = c.tp; c.seq = c.seq + 1 & 7; } else c.tm--; }
    if (mapper == 5) m5clk();
    if (T.tm == 0) { T.tm = T.tp; if (T.len > 0 && T.lin > 0) T.seq = T.seq + 1 & 31; } else T.tm--;
    if (N.tm == 0) { N.tm = N.per; N.sh = N.sh >> 1 | ((N.sh & 1) ^ (N.sh >> ((dov[3] < 0 ? N.mode : dov[3]) ? 6 : 1) & 1)) << 14; } else N.tm--;
    if (!(cyc & 1)) { if (D.tm == 0) { D.tm = (D.rate >> 1) - 1; dstep(); } else D.tm--; }
    if (D.disAt && cyc >= D.disAt) { D.disAt = 0; D.dsb = 1; if (!dmaOn) D.cl = 0; }
    if (dmcDly > 0) dmcDly--; if (!dmcDly && !dmcReq && D.buf < 0 && D.cl > 0 && !D.dsb) dmcReq = 1;
    int pp = pv(P[0]) + pv(P[1]) + (mapper == 5 ? m5v() : 0);
    int tn = dov[2] >= 0 ? ((T.len > 0 && T.lin > 0 && T.tp >= 2 && (DUTY[dov[2]] >> (7 - (T.seq >> 2)) & 1)) ? 15 : 0) : T.tp < 2 ? 7 : (T.seq < 16 ? 15 - T.seq : T.seq - 16);
    int nzv = (N.len && !(N.sh & 1)) ? (N.cst ? N.vol : N.env) : 0;
    double x = tn / 8227.0 + nzv / 12241.0 + D.out / 22638.0 + (mapper == 5 ? m5pcm / 22638.0 : 0);
    sm += (pp ? 95.88 / (8128.0 / pp + 100) : 0) + (x != 0 ? 159.79 / (1 / x + 100) : 0); smF += fsa.fo; sn++; if (mapper == 186) sbSmT += sbOut; if (gm) gSmT += gAo;
    if (++ph >= cps) {
        ph -= cps;
        if (outMode == 0 && !ffw && hooks.audio) {
            fLp += (smF / sn - fLp) * .23;
            double sv = (sm / sn + fLp + (epOn ? (eLast = epN ? epM / epN : eLast) : 0) + sbSmT / sn + gSmT / sn + (animOn ? animPcmNext() : 0)) * .8;
            if (epOn) { double q = std::fabs(sv); if (q > .75) sv = (sv < 0 ? -1 : 1) * (.75 + .25 * std::tanh((q - .75) / .25)); }
            obuf[oi++] = (float)(crushOn ? apuC.one(sv) : sv); if (oi == 4096) aflush();
        }
        sm = 0; sn = 0; smF = 0; epM = 0; epN = 0; sbSmT = 0; gSmT = 0;
    }
}

// ---- EPSM (YMF288) --------------------------------------------------------------------------------------
static const int EP_DT[32][4] = {{0,0,1,2},{0,0,1,2},{0,0,1,2},{0,0,1,2},{0,1,2,2},{0,1,2,3},{0,1,2,3},{0,1,2,3},{0,1,2,4},{0,1,3,4},{0,1,3,4},{0,1,3,5},{0,2,4,5},{0,2,4,6},{0,2,4,6},{0,2,5,7},
 {0,2,5,8},{0,3,6,8},{0,3,6,9},{0,3,7,10},{0,4,8,11},{0,4,8,12},{0,4,9,13},{0,5,10,14},{0,5,11,16},{0,6,12,17},{0,6,13,19},{0,7,14,20},{0,8,16,22},{0,8,16,22},{0,8,16,22},{0,8,16,22}};
static const double EP_LFO[8] = {3.98, 5.56, 6.02, 6.37, 6.88, 9.63, 48.1, 72.2}, EP_PMC[8] = {0, 3.4, 6.7, 10, 14, 20, 40, 80};
static const int EP_AMD[4] = {0, 15, 63, 126};
static double EP_SIN[4096], EP_ATT[1024], EP_SSGV[16];
static const double EP_FB[8] = {0, 1.0 / 64, 1.0 / 32, 1.0 / 16, 1.0 / 8, 1.0 / 4, 1.0 / 2, 1};
static const int EP_SL[16] = {0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448, 992};
static const int EP_OPI[4] = {0, 2, 1, 3};
static const int EP_EGT[17][8] = {{0,1,0,1,0,1,0,1},{0,1,0,1,1,1,0,1},{0,1,1,1,0,1,1,1},{0,1,1,1,1,1,1,1},{1,1,1,1,1,1,1,1},{1,1,1,2,1,1,1,2},{1,2,1,2,1,2,1,2},{1,2,2,2,1,2,2,2},
 {2,2,2,2,2,2,2,2},{2,2,2,4,2,2,2,4},{2,4,2,4,2,4,2,4},{2,4,4,4,2,4,4,4},{4,4,4,4,4,4,4,4},{4,4,4,8,4,4,4,8},{4,8,4,8,4,8,4,8},{4,8,8,8,4,8,8,8},{8,8,8,8,8,8,8,8}};
static int EP_SH[64], EP_RW[64]; static bool epTab = false;
static void epTables() {
    if (epTab) return; epTab = true;
    for (int i = 0; i < 4096; i++) EP_SIN[i] = std::sin(i * M_PI / 2048);
    for (int i = 0; i < 1024; i++) EP_ATT[i] = i >= 1023 ? 0 : std::pow(10, -i * .09375 / 20);
    for (int v_ = 0; v_ < 16; v_++) EP_SSGV[v_] = v_ ? std::pow(2, (v_ - 15) / 2.0) : 0;
    for (int r = 0; r < 64; r++) { EP_SH[r] = r < 48 ? 11 - (r >> 2) : 0; EP_RW[r] = (r < 48 ? (r & 3) : std::min(16, 4 * ((r >> 2) - 11) + (r & 3))) * 8; }
}
static inline int egi(int idx) { return EP_EGT[idx >> 3][idx & 7]; }
static Ep* epNew() {
    epTables(); Ep* E = new Ep(); memset(E, 0, sizeof(Ep));
    E->lfoInc = EP_LFO[0] / EP_FS; for (int i = 0; i < 24; i++) { E->env[i] = 1023; E->st[i] = 3; } for (int i = 0; i < 6; i++) E->lr[i] = 3; E->ns = 1; E->rseed = 1;
    return E;
}
static void epReset() { delete ep; ep = epNew(); for (int c = 0; c < 6; c++) epCh(c); }
static void epPort(int p_, int v_) { Ep* E = ep; if (!(p_ & 1)) E->ad = v_ | (p_ >> 1) << 8; else epWrite(E->ad, v_); }
static void epUni(int d) {
    Ep* E = ep; int b = d >> 1 & 1;
    if (b && !E->o1) { E->uh = d >> 4; E->ua = (d >> 2 & 1) << 1 | (d >> 3 & 1); }
    else if (!b && E->o1) epPort(E->ua, E->uh << 4 | d >> 4);
    E->o1 = b;
}
static void epWrite(int a, int d) {
    Ep* E = ep; int bank = a >> 8, rg = a & 255; d &= 255; E->r[a & 511] = (u8)d;
    if (!bank) {
        if (rg < 0x10) { if (rg == 0x0d) { E->erise = d >> 2 & 1; E->estep = 0; E->ehold = 0; E->elvl = E->erise ? 0 : 15; E->ecn = 0; } return; }
        if (rg < 0x20) { if (rg == 0x10) { bool on = !(d & 128); for (int i = 0; i < 6; i++) if (d >> i & 1) { if (on) { E->rk[i] = 1; E->rt[i] = 0; E->rn[i] = 0; } else E->rk[i] = 0; } } return; }
        if (rg < 0x30) {
            if (rg == 0x22) { E->lfoOn = d >> 3 & 1; E->lfoInc = EP_LFO[d & 7] / EP_FS; if (!E->lfoOn) E->lp = 0; }
            else if (rg == 0x27) { E->ch3 = d >> 6 & 1; epCh(2); }
            else if (rg == 0x28) { int c = d & 7; if (c == 3 || c > 6) return; int ci = c > 3 ? c - 1 : c; for (int k = 0; k < 4; k++) { // epKey
                    int o = ci * 4 + k, on = d >> (4 + k) & 1;
                    if (on) { if (!E->key[o]) { E->key[o] = 1; E->ph[o] = 0; E->st[o] = 0; if (E->ar[o] * 2 + E->rks[o] >= 62) E->env[o] = 0; } }
                    else if (E->key[o]) { E->key[o] = 0; E->st[o] = 3; } } }
            return;
        }
    }
    if (rg < 0x30) return;
    int lo = rg & 3, c = lo + (bank ? 3 : 0), o = c * 4 + EP_OPI[rg >> 2 & 3];
    if (rg < 0xa0) {
        if (lo == 3) return;
        switch (rg >> 4) {
            case 3: E->dt[o] = d >> 4 & 7; E->mul[o] = d & 15; epCh(c); break;
            case 4: E->tl[o] = d & 127; break;
            case 5: E->ks[o] = d >> 6; E->ar[o] = d & 31; epCh(c); break;
            case 6: E->am_[o] = d >> 7; E->d1[o] = d & 31; break;
            case 7: E->d2[o] = d & 31; break;
            case 8: E->sl[o] = d >> 4; E->rr[o] = d & 15; break;
        }
        return;
    }
    if (rg < 0xb0) {
        if (rg < 0xa3) { E->fn[c] = (E->fh & 7) << 8 | d; E->blk[c] = E->fh >> 3 & 7; epCh(c); }
        else if (rg >= 0xa4 && rg < 0xa7) E->fh = d;
        else if (rg >= 0xa8 && rg < 0xab && !bank) { int i = rg & 3; E->fn3[i] = (E->fh3 & 7) << 8 | d; E->blk3[i] = E->fh3 >> 3 & 7; epCh(2); }
        else if (rg >= 0xac && rg < 0xaf && !bank) E->fh3 = d;
        return;
    }
    if (lo == 3) return;
    if (rg < 0xb4) { E->fb[c] = d >> 3 & 7; E->alg[c] = d & 7; }
    else if (rg < 0xb7) { E->lr[c] = d >> 6 & 3; E->ams[c] = d >> 4 & 3; E->pms[c] = d & 7; }
}
static void epCh(int c) {
    Ep* E = ep;
    for (int k = 0; k < 4; k++) {
        int o = c * 4 + k, fn = E->fn[c], bl = E->blk[c];
        if (c == 2 && E->ch3 && k < 3) { int i = k == 0 ? 1 : k == 1 ? 2 : 0; fn = E->fn3[i]; bl = E->blk3[i]; }
        int f11 = fn >> 10 & 1, n3 = (f11 & ((fn >> 9 & 1) | (fn >> 8 & 1) | (fn >> 7 & 1))) | ((f11 ^ 1) & (fn >> 9 & 1) & (fn >> 8 & 1) & (fn >> 7 & 1)), kc = bl << 2 | f11 << 1 | n3;
        int dd = EP_DT[kc][E->dt[o] & 3] * (E->dt[o] & 4 ? -1 : 1), base = (((fn << bl) >> 1) + dd) & 0x1ffff, m = E->mul[o];
        E->inc[o] = (base * (m ? m * 2 : 1)) >> 1; E->rks[o] = kc >> (3 - E->ks[o]);
    }
}
static void epEg(int o) {
    Ep* E = ep; int st = E->st[o], ec = E->ec, env = E->env[o], rt, sh_; int k = E->rks[o];
    if (st == 0) {
        rt = E->ar[o] ? E->ar[o] * 2 + k : 0;
        if (rt >= 62) env = 0;
        else if (rt > 0 && !(ec & ((1 << (sh_ = EP_SH[rt])) - 1))) env += (~env * egi(EP_RW[rt] + (ec >> sh_ & 7))) >> 4;
        if (env <= 0) { env = 0; E->st[o] = 1; }
    } else {
        rt = st == 1 ? (E->d1[o] ? E->d1[o] * 2 + k : 0) : st == 2 ? (E->d2[o] ? E->d2[o] * 2 + k : 0) : E->rr[o] * 4 + 2 + k;
        if (rt > 63) rt = 63;
        if (rt > 0 && !(ec & ((1 << (sh_ = EP_SH[rt])) - 1))) env += egi(EP_RW[rt] + (ec >> sh_ & 7));
        if (st == 1 && env >= EP_SL[E->sl[o]]) E->st[o] = 2;
        if (env >= 1023) env = 1023;
    }
    E->env[o] = env;
}
static double epOp(int o, double mod, double pmm) {
    Ep* E = ep; double a = E->env[o] + (E->tl[o] << 3);
    if (E->am_[o] && E->ams[o >> 2]) a += E->am * EP_AMD[E->ams[o >> 2]];
    int p_ = E->ph[o]; E->ph[o] = (p_ + (pmm == 1 ? E->inc[o] : (int)(E->inc[o] * pmm))) & 0xfffff;
    if (a >= 1023) return 0;
    return EP_SIN[(int)std::floor((p_ / 1048576.0 + mod) * 4096) & 4095] * EP_ATT[(int)a];
}
static double epChan(int c) {
    Ep* E = ep; int b = c * 4; double pmm = (E->pms[c] && E->lfoOn) ? std::pow(2, E->pm * EP_PMC[E->pms[c]] / 1200) : 1; int al = E->alg[c];
    double o1 = epOp(b, (E->f0[c] + E->f1[c]) * EP_FB[E->fb[c]], pmm); E->f1[c] = E->f0[c]; E->f0[c] = o1;
    double o2, o3, s;
    switch (al) {
        case 0: o2 = epOp(b + 1, o1 * 4, pmm); o3 = epOp(b + 2, o2 * 4, pmm); s = epOp(b + 3, o3 * 4, pmm); break;
        case 1: o2 = epOp(b + 1, 0, pmm); o3 = epOp(b + 2, (o1 + o2) * 4, pmm); s = epOp(b + 3, o3 * 4, pmm); break;
        case 2: o2 = epOp(b + 1, 0, pmm); o3 = epOp(b + 2, o2 * 4, pmm); s = epOp(b + 3, (o1 + o3) * 4, pmm); break;
        case 3: o2 = epOp(b + 1, o1 * 4, pmm); o3 = epOp(b + 2, 0, pmm); s = epOp(b + 3, (o2 + o3) * 4, pmm); break;
        case 4: o2 = epOp(b + 1, o1 * 4, pmm); o3 = epOp(b + 2, 0, pmm); s = o2 + epOp(b + 3, o3 * 4, pmm); break;
        case 5: o2 = epOp(b + 1, o1 * 4, pmm); o3 = epOp(b + 2, o1 * 4, pmm); s = o2 + o3 + epOp(b + 3, o1 * 4, pmm); break;
        case 6: o2 = epOp(b + 1, o1 * 4, pmm); o3 = epOp(b + 2, 0, pmm); s = o2 + o3 + epOp(b + 3, 0, pmm); break;
        default: o2 = epOp(b + 1, 0, pmm); o3 = epOp(b + 2, 0, pmm); s = o1 + o2 + o3 + epOp(b + 3, 0, pmm);
    }
    return E->lr[c] ? s : 0;
}
static double epSsg() {
    Ep* E = ep; u8* r = E->r; double acc = 0; int n = 0;
    E->sacc += 250000 / EP_FS;
    while (E->sacc >= 1) {
        E->sacc -= 1; n++;
        for (int i = 0; i < 3; i++) { int p_ = (r[i * 2] | (r[i * 2 + 1] & 15) << 8) ? (r[i * 2] | (r[i * 2 + 1] & 15) << 8) : 1; if (++E->tc[i] >= p_) { E->tc[i] = 0; E->to[i] ^= 1; } }
        if (++E->nc >= ((r[6] & 31) ? (r[6] & 31) : 1) * 2) { E->nc = 0; E->ns = (E->ns >> 1) | ((E->ns ^ E->ns >> 3) & 1) << 16; }
        int ep_ = (r[0x0b] | r[0x0c] << 8) ? (r[0x0b] | r[0x0c] << 8) : 1;
        if (++E->ecn >= ep_) {
            E->ecn = 0;
            if (!E->ehold) {
                if (++E->estep > 15) {
                    int sh_ = r[0x0d], end = E->erise ? 15 : 0;
                    if (!(sh_ & 8)) { E->ehold = 1; E->elvl = 0; }
                    else if (sh_ & 1) { E->ehold = 1; E->elvl = sh_ & 2 ? 15 - end : end; }
                    else { if (sh_ & 2) E->erise ^= 1; E->estep = 0; E->elvl = E->erise ? 0 : 15; }
                } else E->elvl = E->erise ? E->estep : 15 - E->estep;
            }
        }
        int m = r[7];
        for (int i = 0; i < 3; i++) { int v_ = r[8 + i], a = v_ & 16 ? E->elvl : v_ & 15, tt = E->to[i] | (m >> i & 1), z = (E->ns & 1) | (m >> (i + 3) & 1); acc += (tt & z) ? EP_SSGV[a] : 0; }
    }
    return n ? acc / n : 0;
}
static double epRhythm() {
    Ep* E = ep; double T_ = 1 / EP_FS, s = 0;
    if (E->rk[0] | E->rk[1] | E->rk[2] | E->rk[3] | E->rk[4] | E->rk[5]) {
        double m = std::pow(10, -((E->r[0x11] & 63) * .75) / 20);
        E->rseed = (double)(((uint64_t)E->rseed * 1664525ull + 1013904223ull) & 0xffffffffull);
        double w_ = ((uint32_t)E->rseed >> 8) / 8388608.0 - 1, hp = w_ - E->rhp; E->rhp = w_;
        for (int i = 0; i < 6; i++) {
            if (!E->rk[i]) continue;
            double t_ = E->rt[i]++ * T_; int lv = E->r[0x18 + i]; double g = m * std::pow(10, -((lv & 31) * 1.5) / 20) * ((lv >> 6 & 3) ? 1 : 0), vv = 0;
            switch (i) {
                case 0: vv = std::sin(2 * M_PI * (45 * t_ + 3 * (1 - std::exp(-t_ * 30)))) * std::exp(-t_ * 14) * 1.1; break;
                case 1: vv = (w_ * .8 * std::exp(-t_ * 22) + std::sin(2 * M_PI * 190 * t_) * .5 * std::exp(-t_ * 30)); break;
                case 2: vv = (hp * .7 + (std::sin(2 * M_PI * 3100 * t_) > 0 ? .15 : -.15) + (std::sin(2 * M_PI * 4700 * t_) > 0 ? .1 : -.1)) * std::exp(-t_ * 5.5); break;
                case 3: vv = hp * .8 * std::exp(-t_ * 38); break;
                case 4: vv = std::sin(2 * M_PI * (110 * t_ + 3.3 * (1 - std::exp(-t_ * 18)))) * std::exp(-t_ * 11); break;
                default: vv = (hp * .5 + std::sin(2 * M_PI * 1750 * t_) * .6) * std::exp(-t_ * 110);
            }
            if (t_ > 1.5) E->rk[i] = 0; s += vv * g;
        }
    }
    return s;
}
static double epGen() {
    Ep* E = ep;
    if (E->lfoOn) { E->lp += E->lfoInc; if (E->lp >= 1) E->lp -= 1; double t_ = E->lp < .5 ? E->lp * 2 : 2 - E->lp * 2; E->am = t_; E->pm = t_ * 2 - 1; } else E->am = E->pm = 0;
    if (++E->e3 >= 3) { E->e3 = 0; E->ec = E->ec + 1 & 0xffffff; for (int o = 0; o < 24; o++) epEg(o); }
    double s = 0; for (int c = 0; c < 6; c++) s += epChan(c);
    double ssg = epSsg(), rh = epRhythm();
    return (s * .2 + ssg * .1 + rh * .3) * epVol;
}
static void epUpd() { epOn = epMode == 2 ? 0 : (epMode == 1 || epHdr || epSeen) ? 1 : 0; }

// ---- MIDI view of the APU -------------------------------------------------------------------------------
static void send_(int a, int b, int c_) { if ((outMode == 1 || outMode == 3) && hooks.midi) hooks.midi(a, b, c_); }
struct Tgt { bool act; double n; int v; };
static Tgt tgtOf(int i) {
    Chan& c = *ch[i]; int v_ = i == 2 ? 15 : c.cst ? c.vol : c.env; bool act = c.en && c.len > 0 && v_ > 0; double n = 0;
    if (i == 2) act = act && c.lin > 0 && c.tp >= 2; else if (i < 2) act = act && c.tp >= 8 && swT(c) <= 0x7ff;
    if (i < 3 && act) { n = 69 + 12 * std::log2(cpuHz / ((i == 2 ? 32 : 16) * (c.tp + 1)) / 440); if (n < 12 || n > 120) act = false; }
    return {act, n, v_};
}
static void midiUpd(int i, Tgt t_) {
    Chan& c = *ch[i]; int b = std::max(0, std::min(16383, 8192 + (int)jsRound((t_.n - c.cur) * 4096))), e = (int)jsRound(t_.v * 127 / 15.0);
    if (b != c.curB) { c.curB = b; send_(0xe0 | MCH[i], b & 127, b >> 7); }
    if (e != c.curE) { c.curE = e; send_(0xb0 | MCH[i], 11, e); }
}
static void midiOn(int i, Tgt t_) { Chan& c = *ch[i]; c.cur = (int)jsRound(t_.n); c.curB = c.curE = -1; midiUpd(i, t_); send_(0x90 | MCH[i], c.cur, 100); }
static void midiOff(int i) { Chan& c = *ch[i]; if (c.cur >= 0) send_(0x80 | MCH[i], c.cur, 0); c.cur = -1; }
static const int MIDIPG[4] = {81, 82, 80, 82};
// ---- "MarioNES MIDI": the sound scheme of MarioNES v1.5 (a 2004 Visual Basic emulator that played the APU through the Windows MIDI synth) --------
// MIDI channels 0-3 = square 1, square 2, triangle, noise. General MIDI programs (0-based) 80 Lead 1 (square), 80 Lead 1 (square), 74 Recorder, 127 Gunshot.
// Plain note-on / note-off only: no pitch bend, no volume controller, no duty-cycle patch switching, no DMC. Velocity is taken from the channel volume when the note starts.
static const int MMPROG[4] = {80, 80, 74, 127};
static int mmLast = -1;
static void mmOn(int i, int n, int vel) { ch[i]->cur = n; send_(0x90 | i, n, vel); }
static void mmOff(int i) { Chan& c = *ch[i]; if (c.cur >= 0) send_(0x80 | i, c.cur, 0); c.cur = -1; }
static void apuFrameMM() {
    if (mmLast != 3) { mmLast = 3; for (int i = 0; i < 4; i++) { send_(0xb0 | i, 123, 0); send_(0xc0 | i, MMPROG[i], 0); ch[i]->cur = -1; } }
    for (int i = 0; i < 4; i++) {
        Chan& c = *ch[i]; int trig = c.trig; c.trig = 0; Tgt t_ = tgtOf(i); int vel = std::max(1, std::min(127, (int)jsRound(t_.v * 127 / 15.0)));
        if (i == 3) {
            if (trig) { mmOff(3); if (t_.act) { int per = std::max(4, c.per); mmOn(3, std::max(24, std::min(96, 96 - (int)jsRound(6 * std::log2(per / 4.0)))), vel); } }
            else if (!t_.act) mmOff(3);
            continue;
        }
        if (!t_.act) { mmOff(i); continue; }
        int n = (int)jsRound(t_.n); if (c.cur != n) { mmOff(i); mmOn(i, n, vel); }
    }
}
static void apuFrame() {
    if (outMode != 3) mmLast = -1;
    if (outMode == 0) { for (auto* c : ch) c->trig = 0; return; }
    if (outMode == 3) { apuFrameMM(); return; }
    for (int i = 0; i < 3; i++) { Chan& c = *ch[i]; int d = i < 2 ? effD(c) : dov[2], p_ = d < 0 ? 38 : MIDIPG[d]; if (c.curD != d) { c.curD = d; send_(0xc0 | MCH[i], p_, 0); } }
    for (int i = 0; i < 4; i++) {
        Chan& c = *ch[i]; if (!c.trig) continue; c.trig = 0; Tgt t_ = tgtOf(i);
        if (i == 3) { int sh_ = dov[3] < 0 ? c.mode : dov[3]; if (t_.act) send_(0x99, sh_ ? (c.per >= 762 ? 41 : c.per >= 128 ? 40 : 46) : (c.per >= 762 ? 36 : c.per >= 128 ? 38 : 42), std::max(1, (int)jsRound(t_.v * 127 / 15.0))); }
        else { midiOff(i); if (t_.act) midiOn(i, t_); }
    }
    for (int i = 0; i < 3; i++) {
        Chan& c = *ch[i]; Tgt t_ = tgtOf(i);
        if (!t_.act) { midiOff(i); continue; }
        if (c.cur < 0) midiOn(i, t_); else if (std::fabs(t_.n - c.cur) >= .75) { midiOff(i); midiOn(i, t_); } else midiUpd(i, t_);
    }
}
static void panic_() { for (int m : MCH) send_(0xb0 | m, 123, 0); for (auto* c : ch) c->cur = -1; }
static void midiInit_() { mmLast = -1; if (outMode == 3) return; for (int i = 0; i < 3; i++) send_(0xc0 | i, PROG_[i], 0); for (auto* c : ch) c->curD = -1; }

} // namespace nes
