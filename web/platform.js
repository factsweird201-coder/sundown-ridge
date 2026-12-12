// SUNDOWN RIDGE - browser helpers (--pre-js): canvas text rasterising, Web Audio, saves.
var SRP = (function () {
  const P = {};
  function ctx2d(w, h) {
    const c = document.createElement('canvas'); c.width = w; c.height = h;
    return c.getContext('2d', { willReadFrequently: true });
  }
  const BODY = "Georgia, 'Palatino Linotype', 'Book Antiqua', Palatino, 'Times New Roman', serif";
  const TITLE = "Rockwell, 'Rockwell Extra Bold', 'Bookman Old Style', 'Iowan Old Style', Georgia, serif";

  // Fills a 1024x2048 RGBA atlas (coverage in rgb, alpha 255) and 2x96 glyph records of 9 floats.
  P.fontAtlas = function (outPtr, AW, AH, glyphPtr, lhPtr, px0, px1) {
    const g = ctx2d(AW, AH);
    g.fillStyle = '#fff'; g.textBaseline = 'alphabetic';
    const fonts = ['600 ' + px0 + 'px ' + BODY, 'bold ' + px1 + 'px ' + TITLE];
    let x = 2, y = 2, rowH = 0;
    const G = HEAPF32.subarray(glyphPtr >> 2, (glyphPtr >> 2) + 2 * 96 * 9);
    for (let f = 0; f < 2; f++) {
      g.font = fonts[f];
      const m = g.measureText('Mg');
      let asc = Math.ceil(m.fontBoundingBoxAscent || m.actualBoundingBoxAscent * 1.1), desc = Math.ceil(m.fontBoundingBoxDescent || m.actualBoundingBoxDescent * 1.3);
      const lineH = asc + desc;
      // cells must hold every glyph's real ink, or neighbours bleed into each other
      let inkA = 0, inkD = 0;
      for (let c = 33; c < 127; c++) { const t = g.measureText(String.fromCharCode(c)); inkA = Math.max(inkA, t.actualBoundingBoxAscent || 0); inkD = Math.max(inkD, t.actualBoundingBoxDescent || 0); }
      const top = Math.max(0, Math.ceil(inkA) - asc) + 2, bot = Math.max(0, Math.ceil(inkD) - desc) + 2;
      HEAPF32[(lhPtr >> 2) + f] = lineH;
      if (f === 1) { x = 2; y += rowH + 4; rowH = 0; }
      for (let c = 32; c < 128; c++) {
        const ch = String.fromCharCode(c);
        const mt = g.measureText(ch);
        const adv = mt.width, pad = 4;
        const left = Math.max(0, Math.ceil(mt.actualBoundingBoxLeft || 0)), right = Math.max(0, Math.ceil((mt.actualBoundingBoxRight || 0) - adv));
        const gw = Math.ceil(adv) + pad * 2 + left + right, gh = lineH + 2, cellH = gh + top + bot;
        if (x + gw >= AW) { x = 2; y += rowH + 6; rowH = 0; }
        if (y + cellH >= AH) break;
        g.save(); g.beginPath(); g.rect(x, y, gw, cellH); g.clip();
        g.fillText(ch, x + pad + left, y + top + asc);
        g.restore();
        const o = (f * 96 + c - 32) * 9;
        G[o] = x / AW; G[o + 1] = (y + top) / AH; G[o + 2] = (x + gw) / AW; G[o + 3] = (y + top + gh) / AH;
        G[o + 4] = gw; G[o + 5] = gh; G[o + 6] = -(pad + left); G[o + 7] = 0; G[o + 8] = adv;
        x += gw + 3; rowH = Math.max(rowH, cellH);
      }
    }
    const src = g.getImageData(0, 0, AW, AH).data;
    const dst = HEAPU8.subarray(outPtr, outPtr + AW * AH * 4);
    for (let i = 0; i < AW * AH; i++) { const v = src[i * 4 + 3]; dst[i * 4] = v; dst[i * 4 + 1] = v; dst[i * 4 + 2] = v; dst[i * 4 + 3] = 255; }
  };

  // Bold serif text as an 8-bit coverage mask; returns (W << 16) | H, or 0 if it doesn't fit.
  P.textRaster = function (textPtr, px, bold, outPtr, maxBytes) {
    const text = UTF8ToString(textPtr);
    let g = ctx2d(8, 8);
    const font = (bold ? 'bold ' : '') + px + 'px ' + BODY;
    g.font = font;
    const m = g.measureText(text);
    const asc = Math.ceil(m.fontBoundingBoxAscent || px * 0.9), desc = Math.ceil(m.fontBoundingBoxDescent || px * 0.25);
    const W = Math.ceil(m.width) + 8, H = asc + desc + 8;
    if (W * H > maxBytes || W > 65535 || H > 65535) return 0;
    g = ctx2d(W, H); g.font = font; g.fillStyle = '#fff'; g.textBaseline = 'alphabetic';
    g.fillText(text, 4, 4 + asc);
    const src = g.getImageData(0, 0, W, H).data;
    for (let i = 0; i < W * H; i++) HEAPU8[outPtr + i] = src[i * 4 + 3];
    return (W << 16) | H;
  };

  // ---- Web Audio: every sound is synthesised in C++ and handed over once as 16-bit PCM
  const A = { ctx: null, bufs: {}, loops: {}, voices: 0, master: null };
  P.audioInit = function () {
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return;
    A.ctx = new AC();
    A.master = A.ctx.createGain(); A.master.connect(A.ctx.destination);
    if (/[?&](tour|models|mute)\b/.test(location.search)) A.master.gain.value = 0;   // test runs (and ?mute) stay silent
    const resume = () => { if (A.ctx.state !== 'running') A.ctx.resume(); };
    for (const ev of ['pointerdown', 'keydown', 'touchstart']) window.addEventListener(ev, resume, true);
  };
  P.audioBuffer = function (id, ptr, n, rate) {
    if (!A.ctx) return;
    const b = A.ctx.createBuffer(1, n, rate);
    const d = b.getChannelData(0), s = HEAP16.subarray(ptr >> 1, (ptr >> 1) + n);
    for (let i = 0; i < n; i++) d[i] = s[i] / 32768;
    A.bufs[id] = b;
  };
  P.audioPlay = function (id, vol, pitch, pan) {
    if (!A.ctx || A.ctx.state !== 'running' || A.voices >= 40 || !A.bufs[id]) return;
    const s = A.ctx.createBufferSource(); s.buffer = A.bufs[id]; s.playbackRate.value = pitch;
    const g = A.ctx.createGain(); g.gain.value = vol;
    let node = s; s.connect(g); node = g;
    if (A.ctx.createStereoPanner) { const p = A.ctx.createStereoPanner(); p.pan.value = pan; g.connect(p); node = p; }
    node.connect(A.master);
    A.voices++; s.onended = () => { A.voices--; };
    s.start();
  };
  P.audioLoop = function (id, vol) {
    if (!A.ctx || !A.bufs[id]) return;
    let L = A.loops[id];
    if (!L) {
      if (vol <= 0.001) return;
      const s = A.ctx.createBufferSource(); s.buffer = A.bufs[id]; s.loop = true;
      const g = A.ctx.createGain(); g.gain.value = 0;
      s.connect(g); g.connect(A.master); s.start();
      L = A.loops[id] = { g, v: -1 };
    }
    if (Math.abs(L.v - vol) > 0.001) { L.g.gain.value = vol; L.v = vol; }
  };

  // ---- saves live in localStorage between visits
  P.persist = function (pathPtr) {
    const path = UTF8ToString(pathPtr);
    try { localStorage.setItem('sundown-ridge:' + path, FS.readFile(path, { encoding: 'utf8' })); } catch (e) { console.warn('save failed', e); }
  };
  P.restore = function () {
    for (const f of ['save.txt', 'settings.txt']) {
      try { const v = localStorage.getItem('sundown-ridge:' + f); if (v !== null) FS.writeFile(f, v); } catch (e) {}
    }
  };
  return P;
})();
Module.preRun = Module.preRun || [];
Module.preRun.push(function () { SRP.restore(); });

// pointer lock may only be requested from a click, so the game just says whether it wants it
(function () {
  const c = Module.canvas;
  let want = false;
  const locked = () => document.pointerLockElement === c;
  const hint = () => { const h = document.getElementById('hint'); if (h) h.style.display = want && !locked() ? 'block' : 'none'; };
  // if the browser refuses pointer lock (embedded frames, some kiosks), clicks must still reach the game
  Module.lockFailed = 0;
  const failed = () => { Module.lockFailed = 1; };
  document.addEventListener('pointerlockerror', failed);
  function grab() {
    if (!want || locked()) return;
    try {
      const p = c.requestPointerLock({ unadjustedMovement: true });
      if (p && p.catch) p.catch(() => {
        try { const q = c.requestPointerLock(); if (q && q.catch) q.catch(failed); } catch (e) { failed(); }
      });
    } catch (e) { failed(); }
  }
  Module.setWantLock = function (w) {
    want = !!w;
    if (!want && locked()) document.exitPointerLock();
    hint();
  };
  c.addEventListener('mousedown', grab);
  document.addEventListener('pointerlockchange', hint);
})();
