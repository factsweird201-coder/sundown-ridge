// SUNDOWN RIDGE - WebGPU backend (JavaScript half). Included with --pre-js.
// The C++ renderer records a D3D12-shaped command stream (src/web/d3d_shim.h);
// SRG.submit() replays it with WebGPU once per frame.
var SRG = (function () {
  const G = { bufs: [null, null], texs: [null], pipes: [null], modules: {}, errCount: 0, bgCache: new Map(), slotBufs: [], frame: 0 };
  const TEXFMT = { 2: 'rgba32float', 10: 'rgba16float', 16: 'rg32float', 24: 'rgb10a2unorm', 26: 'rg11b10ufloat', 28: 'rgba8unorm', 29: 'rgba8unorm-srgb',
    30: 'rgba8uint', 34: 'rg16float', 40: 'depth32float', 41: 'r32float', 42: 'r32uint', 49: 'rg8unorm', 54: 'r16float', 55: 'depth16unorm', 61: 'r8unorm', 87: 'bgra8unorm' };
  const VFMT = { 2: 'float32x4', 6: 'float32x3', 16: 'float32x2', 41: 'float32', 28: 'unorm8x4', 30: 'uint8x4', 42: 'uint32', 10: 'float16x4', 34: 'float16x2' };
  const CMP = { 1: 'never', 2: 'less', 3: 'equal', 4: 'less-equal', 5: 'greater', 6: 'not-equal', 7: 'greater-equal', 8: 'always' };
  const CULL = { 1: 'none', 2: 'front', 3: 'back' };
  const SWAP = 0xFFFFFFFF;
  // group 1 binding kinds (t1..t15), identical in every shader
  const KIND = { 1: '2d', 2: '2d', 3: 'depth', 4: '2d', 5: '2d', 6: '2d', 7: '2d', 8: '2d', 9: '2d-array', 10: '2d-array', 11: '2d', 12: '2d', 13: 'buffer', 14: '3d', 15: '2d-array' };
  const UB = 4096;          // bytes bound per uniform buffer binding
  const UPLOAD = (24 << 20) + 65536;

  G.fail = function (msg) {
    console.error('Sundown Ridge:', msg);
    if (Module.onFatal) Module.onFatal(String(msg));
  };

  G.init = async function () {
    if (!navigator.gpu) throw new Error('nogpu');
    const adapter = await navigator.gpu.requestAdapter({ powerPreference: 'high-performance' });
    if (!adapter) throw new Error('noadapter');
    const feats = [];
    for (const f of ['float32-filterable']) if (adapter.features.has(f)) feats.push(f);
    G.f32filter = feats.includes('float32-filterable');
    const want = { maxBufferSize: 268435456, maxStorageBufferBindingSize: 134217728, maxTextureArrayLayers: 256, maxTextureDimension2D: 8192 };
    const limits = {};
    for (const k in want) limits[k] = Math.min(want[k], adapter.limits[k]);
    G.dev = await adapter.requestDevice({ requiredFeatures: feats, requiredLimits: limits });
    G.dev.lost.then(info => { if (info.reason !== 'destroyed') G.fail('The graphics device was lost: ' + info.message); });
    G.dev.onuncapturederror = e => { if (G.errCount++ < 30) console.error('WebGPU:', e.error.message); };
    G.canvas = Module.canvas;
    G.ctx = G.canvas.getContext('webgpu');
    G.fmt = navigator.gpu.getPreferredCanvasFormat();
    G.makeStatic();
  };

  G.makeStatic = function () {
    const d = G.dev, VF = GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT;
    G.upload = d.createBuffer({ size: UPLOAD, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.VERTEX | GPUBufferUsage.INDEX | GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST });
    G.bufs[1] = { buf: G.upload, size: UPLOAD };
    const clamp = { addressModeU: 'clamp-to-edge', addressModeV: 'clamp-to-edge', addressModeW: 'clamp-to-edge' };
    G.samplers = [
      d.createSampler({ addressModeU: 'repeat', addressModeV: 'repeat', addressModeW: 'repeat', magFilter: 'linear', minFilter: 'linear', mipmapFilter: 'linear', maxAnisotropy: 8 }),
      d.createSampler({ ...clamp, magFilter: 'linear', minFilter: 'linear', mipmapFilter: 'linear' }),
      d.createSampler({ ...clamp, magFilter: 'linear', minFilter: 'linear', mipmapFilter: 'nearest', compare: 'less-equal' }),
      d.createSampler({ ...clamp, magFilter: 'nearest', minFilter: 'nearest', mipmapFilter: 'nearest' }),
    ];
    const ub = { buffer: { type: 'uniform', hasDynamicOffset: true } };
    G.bgl0 = d.createBindGroupLayout({ entries: [
      { binding: 0, visibility: VF, ...ub }, { binding: 1, visibility: VF, ...ub }, { binding: 2, visibility: VF, ...ub },
      { binding: 4, visibility: VF, sampler: { type: 'filtering' } }, { binding: 5, visibility: VF, sampler: { type: 'filtering' } },
      { binding: 6, visibility: VF, sampler: { type: 'comparison' } }, { binding: 7, visibility: VF, sampler: { type: 'filtering' } }] });
    const e1 = [];
    const fl = G.f32filter ? 'float' : 'unfilterable-float';
    for (let b = 1; b <= 15; b++) {
      const k = KIND[b];
      if (k === 'buffer') e1.push({ binding: b, visibility: VF, buffer: { type: 'read-only-storage' } });
      else if (k === 'depth') e1.push({ binding: b, visibility: VF, texture: { sampleType: 'depth', viewDimension: '2d' } });
      else e1.push({ binding: b, visibility: VF, texture: { sampleType: 'float', viewDimension: k } });
    }
    G.bgl1 = d.createBindGroupLayout({ entries: e1 });
    G.layout = d.createPipelineLayout({ bindGroupLayouts: [G.bgl0, G.bgl1] });
    G.bg0 = d.createBindGroup({ layout: G.bgl0, entries: [
      { binding: 0, resource: { buffer: G.upload, offset: 0, size: UB } }, { binding: 1, resource: { buffer: G.upload, offset: 0, size: UB } },
      { binding: 2, resource: { buffer: G.upload, offset: 0, size: UB } },
      { binding: 4, resource: G.samplers[0] }, { binding: 5, resource: G.samplers[1] }, { binding: 6, resource: G.samplers[2] }, { binding: 7, resource: G.samplers[3] }] });
    // stand-ins for null descriptors
    const mk = (dim, fmt, usage, size) => d.createTexture({ size, dimension: dim, format: fmt, usage });
    const TB = GPUTextureUsage.TEXTURE_BINDING;
    G.dummy = {
      '2d': mk('2d', 'rgba8unorm', TB, [1, 1, 1]).createView(),
      '2d-array': mk('2d', 'rgba8unorm', TB, [1, 1, 1]).createView({ dimension: '2d-array' }),
      '3d': mk('3d', 'rgba8unorm', TB, [1, 1, 1]).createView(),
      depth: mk('2d', 'depth32float', TB | GPUTextureUsage.RENDER_ATTACHMENT, [1, 1, 1]).createView(),
      buffer: d.createBuffer({ size: 256, usage: GPUBufferUsage.STORAGE }),
    };
    // depth -> r32float copy, for passes that read scene depth as an ordinary float texture
    const m = d.createShaderModule({ code: `
      @group(0) @binding(0) var t: texture_depth_2d;
      @vertex fn vs(@builtin(vertex_index) i: u32) -> @builtin(position) vec4f {
        let p = vec2f(f32((i << 1u) & 2u), f32(i & 2u)); return vec4f(p * 2.0 - 1.0, 0.0, 1.0); }
      @fragment fn fs(@builtin(position) p: vec4f) -> @location(0) vec4f {
        return vec4f(textureLoad(t, vec2i(p.xy), 0), 0.0, 0.0, 1.0); }` });
    G.mirrorPipe = d.createRenderPipeline({ layout: 'auto', vertex: { module: m, entryPoint: 'vs' },
      fragment: { module: m, entryPoint: 'fs', targets: [{ format: 'r32float' }] }, primitive: { topology: 'triangle-list' } });
  };

  G.configure = function (w, h) {
    G.ctx.configure({ device: G.dev, format: G.fmt, alphaMode: 'opaque' });
    G.w = w; G.h = h;
  };

  // ------------------------------------------------------------ resources
  G.createBuffer = function (ptr, size) {
    const s = (size + 3) & ~3;
    const buf = G.dev.createBuffer({ size: Math.max(16, s), usage: GPUBufferUsage.VERTEX | GPUBufferUsage.INDEX | GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST });
    if (ptr) {
      if (s === size) G.dev.queue.writeBuffer(buf, 0, HEAPU8.buffer, ptr, s);
      else { const tmp = new Uint8Array(s); tmp.set(HEAPU8.subarray(ptr, ptr + size)); G.dev.queue.writeBuffer(buf, 0, tmp); }
    }
    G.bufs.push({ buf, size: s });
    return G.bufs.length - 1;
  };

  G.createTexture = function (w, h, d, is3d, fmt, mips, layers, ptr, bpp, rowPitch) {
    const format = TEXFMT[fmt];
    const tex = G.dev.createTexture({ size: [w, h, is3d ? d : layers], dimension: is3d ? '3d' : '2d', format, mipLevelCount: mips,
      usage: GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_DST });
    if (ptr) {
      const q = G.dev.queue;
      if (is3d) q.writeTexture({ texture: tex }, HEAPU8, { offset: ptr, bytesPerRow: w * bpp, rowsPerImage: h }, [w, h, d]);
      else {
        let off = ptr;
        for (let l = 0; l < layers; l++)
          for (let m = 0; m < mips; m++) {
            const mw = Math.max(1, w >> m), mh = Math.max(1, h >> m);
            const pitch = (m === 0 && layers === 1) ? rowPitch : mw * bpp;
            q.writeTexture({ texture: tex, mipLevel: m, origin: [0, 0, l] }, HEAPU8, { offset: off, bytesPerRow: pitch, rowsPerImage: mh }, [mw, mh, 1]);
            off += pitch * mh;
          }
      }
    }
    G.texs.push({ tex, w, h, dim: is3d ? '3d' : '2d', layers: is3d ? 1 : layers, format, isDepth: false, views: {} });
    return G.texs.length - 1;
  };

  G.createTarget = function (w, h, fmt) {
    const format = TEXFMT[fmt];
    const isDepth = format.startsWith('depth');
    const tex = G.dev.createTexture({ size: [w, h, 1], format, usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING });
    G.texs.push({ tex, w, h, dim: '2d', layers: 1, format, isDepth, views: {}, att: tex.createView(), dirty: true, mirror: null });
    return G.texs.length - 1;
  };

  G.destroyTexture = function (id) {
    const t = G.texs[id]; if (!t) return;
    t.tex.destroy(); if (t.mirror) t.mirror.tex.destroy();
    G.texs[id] = null; G.bgCache.clear();
  };
  G.destroyBuffer = function (id) { const b = G.bufs[id]; if (b && id > 1) { b.buf.destroy(); G.bufs[id] = null; } };

  function viewOf(t, dim) {
    let v = t.views[dim];
    if (!v) v = t.views[dim] = t.tex.createView({ dimension: dim });
    return v;
  }

  // ------------------------------------------------------------ shaders + pipelines
  function moduleFor(entry) {
    let m = G.modules[entry];
    if (m) return m;
    const code = window.SR_SHADERS[entry];
    if (!code) throw new Error('missing shader ' + entry);
    m = { mod: G.dev.createShaderModule({ code, label: entry }), inputs: {}, outputs: 1 };
    const sig = code.slice(code.search(/@(vertex|fragment)\s*\n\s*fn /));
    const head = sig.slice(0, sig.indexOf('{'));
    for (const x of head.matchAll(/@location\((\d+)\) in_u002e_var_u002e_(\w+?)_?:/g)) m.inputs[x[2]] = +x[1];
    const fo = code.match(/struct FragmentOutput \{([^}]*)\}/);
    m.outputs = fo ? (fo[1].match(/@location/g) || []).length : (/->\s*@location\(0\)/.test(head) ? 1 : 0);
    G.modules[entry] = m;
    return m;
  }

  G.createPipeline = function (jsonPtr) {
    const p = JSON.parse(UTF8ToString(jsonPtr));
    p.variants = new Map();
    p.nslots = 0;
    for (const e of p.layout) p.nslots = Math.max(p.nslots, e.slot + 1);
    try { moduleFor(p.vs); if (p.ps) moduleFor(p.ps); } catch (e) { G.fail(e.message); }
    G.pipes.push(p);
    return G.pipes.length - 1;
  };

  function blendFor(kind, fmt) {
    if (kind === 0 || /32float|uint/.test(fmt)) return undefined;
    const B = (cs, cd, as, ad) => ({ color: { srcFactor: cs, dstFactor: cd, operation: 'add' }, alpha: { srcFactor: as, dstFactor: ad, operation: 'add' } });
    if (kind === 1) return B('src-alpha', 'one-minus-src-alpha', 'one', 'one-minus-src-alpha');
    if (kind === 2) return B('src-alpha', 'one', 'zero', 'one');
    return B('one', 'one-minus-src-alpha', 'one', 'one-minus-src-alpha');
  }

  function variant(p, strides, colorFmts, depthFmt) {
    const key = strides.join(',') + '|' + colorFmts.join(',') + '|' + depthFmt;
    let gp = p.variants.get(key);
    if (gp) return gp;
    const vm = moduleFor(p.vs);
    const buffers = [];
    for (let s = 0; s < p.nslots; s++) buffers.push({ arrayStride: strides[s] || 0, stepMode: 'vertex', attributes: [] });
    for (const e of p.layout) {
      let loc = vm.inputs[e.sem + e.idx];
      if (loc === undefined && e.idx === 0) loc = vm.inputs[e.sem];
      if (loc === undefined) continue;
      const b = buffers[e.slot];
      b.stepMode = e.inst ? 'instance' : 'vertex';
      b.attributes.push({ shaderLocation: loc, offset: e.off, format: VFMT[e.fmt] });
    }
    const desc = { layout: G.layout, label: p.vs + '/' + p.ps,
      vertex: { module: vm.mod, entryPoint: p.vs, buffers },
      primitive: { topology: 'triangle-list', frontFace: 'cw', cullMode: CULL[p.cull] || 'none' } };
    if (p.ps) {
      const fm = moduleFor(p.ps);
      desc.fragment = { module: fm.mod, entryPoint: p.ps,
        targets: colorFmts.map((f, i) => ({ format: f, blend: blendFor(p.blend, f), writeMask: i < fm.outputs ? GPUColorWrite.ALL : 0 })) };
    } else if (colorFmts.length) {
      return null;
    }
    if (depthFmt) {
      const test = p.dt && p.ds !== 0;
      desc.depthStencil = { format: depthFmt, depthWriteEnabled: !!(test && p.dw), depthCompare: test ? CMP[p.df] : 'always',
        depthBias: p.bias | 0, depthBiasSlopeScale: p.slope || 0, depthBiasClamp: 0 };
    }
    gp = G.dev.createRenderPipeline(desc);
    p.variants.set(key, gp);
    return gp;
  }

  // ------------------------------------------------------------ frame replay
  const LEN = { 1: 2, 2: 4, 3: 2, 4: 6, 5: 5, 6: 5, 7: 6, 8: 5, 9: 2, 10: 5, 11: 5, 13: 1 };

  function ensureMirror(t) {
    if (!t.mirror) {
      const tex = G.dev.createTexture({ size: [t.w, t.h, 1], format: 'r32float', usage: GPUTextureUsage.RENDER_ATTACHMENT | GPUTextureUsage.TEXTURE_BINDING });
      t.mirror = { tex, view: tex.createView(), id: 'm' + t.w + 'x' + t.h + ':' + Math.random() };
      t.mirrorBG = G.dev.createBindGroup({ layout: G.mirrorPipe.getBindGroupLayout(0), entries: [{ binding: 0, resource: t.att }] });
    }
    return t.mirror;
  }

  G.submit = function (cmdPtr, ncmd, tabPtr, ntab, srvPtr, nsrv, upPtr, upUsed) {
    const dev = G.dev, H = HEAPU32, F = HEAPF32;
    if (upUsed) dev.queue.writeBuffer(G.upload, 0, HEAPU8.buffer, upPtr, (upUsed + 3) & ~3);
    const srv = H.subarray(srvPtr >> 2, (srvPtr >> 2) + nsrv * 4);
    const tab = H.subarray(tabPtr >> 2, (tabPtr >> 2) + ntab * 15);
    for (let s = 1; s < nsrv; s++) if (srv[s * 4] === 2) {
      const off = srv[s * 4 + 2], size = srv[s * 4 + 3];
      let sb = G.slotBufs[s];
      if (!sb || sb.size < size) {
        sb = G.slotBufs[s] = { buf: dev.createBuffer({ size: Math.max(256, size * 2), usage: GPUBufferUsage.STORAGE | GPUBufferUsage.COPY_DST }), size: Math.max(256, size * 2), gen: Math.random() };
        G.bgCache.clear();
      }
      dev.queue.writeBuffer(sb.buf, 0, HEAPU8.buffer, upPtr + off, (size + 3) & ~3);
    }

    const enc = dev.createCommandEncoder();
    const swapView = G.ctx.getCurrentTexture().createView();
    let pass = null, passAtt = [], passColorFmts = [], passDepthFmt = '', passW = 1, passH = 1;
    let tColors = [], tDepth = 0, clearC = [], clearD = null;
    let pipeId = 0, curGP = null, cb = [0, 0, 0], cbDirty = true, table = -1, tableDirty = true;
    const vb = [], vbDirty = [true, true, true, true];
    let ib = null, ibDirty = true;
    let vp = [0, 0, 1, 1], sc = [0, 0, 1, 1], vpDirty = true;

    function texOf(id) { return id === SWAP ? null : G.texs[id]; }
    function endPass() { if (pass) { pass.end(); pass = null; } }

    function resolve(b, slot) {
      const k = KIND[b];
      const s = slot | 0;
      const kind = srv[s * 4], id = srv[s * 4 + 1];
      if (k === 'buffer') {
        const sb = kind === 2 ? G.slotBufs[s] : null;
        return sb ? ['p' + s + ':' + sb.gen, { buffer: sb.buf }] : ['pd', { buffer: G.dummy.buffer }];
      }
      const t = kind === 1 ? G.texs[id] : null;
      if (!t || passAtt.includes(id)) return ['d' + k, G.dummy[k]];
      if (k === 'depth') return t.isDepth ? ['t' + id, t.att] : ['d' + k, G.dummy[k]];
      if (t.isDepth) { const m = t.mirror; return m ? [m.id, m.view] : ['d' + k, G.dummy[k]]; }
      if (k === '3d') return t.dim === '3d' ? ['t' + id, viewOf(t, '3d')] : ['d3d', G.dummy['3d']];
      if (t.dim === '3d') return ['d' + k, G.dummy[k]];
      if (k === '2d' && t.layers > 1) return ['d2d', G.dummy['2d']];
      return ['t' + id + k, viewOf(t, k)];
    }

    function group1(ti) {
      const res = [], keys = [];
      for (let b = 1; b <= 15; b++) { const r = resolve(b, ti >= 0 ? tab[ti * 15 + b - 1] : 0); keys.push(r[0]); res.push(r[1]); }
      const key = keys.join('|');
      let bg = G.bgCache.get(key);
      if (!bg) {
        if (G.bgCache.size > 3000) G.bgCache.clear();
        bg = dev.createBindGroup({ layout: G.bgl1, entries: res.map((r, i) => ({ binding: i + 1, resource: r })) });
        G.bgCache.set(key, bg);
      }
      return bg;
    }

    // refresh r32float copies of any depth buffer the coming pass reads as a float texture
    function prepareMirrors(from) {
      const end = (cmdPtr >> 2) + ncmd;
      const list = table >= 0 ? [table] : [];
      for (let i = from; i < end;) {
        const op = H[i];
        if (op === 12) break;
        if (op === 3) list.push(H[i + 1]);
        i += LEN[op] || 1;
      }
      for (const ti of list) {
        {
          for (let b = 1; b <= 15; b++) {
            if (KIND[b] === 'depth' || KIND[b] === 'buffer') continue;
            const s = tab[ti * 15 + b - 1];
            if (srv[s * 4] !== 1) continue;
            const id = srv[s * 4 + 1], t = G.texs[id];
            if (!t || !t.isDepth || (!t.dirty && t.mirror) || id === tDepth) continue;
            const m = ensureMirror(t);
            const mp = enc.beginRenderPass({ colorAttachments: [{ view: m.view, loadOp: 'clear', clearValue: [1, 0, 0, 0], storeOp: 'store' }] });
            mp.setPipeline(G.mirrorPipe); mp.setBindGroup(0, t.mirrorBG); mp.draw(3); mp.end();
            t.dirty = false;
          }
        }
      }
    }

    function beginPass(at) {
      prepareMirrors(at);
      passAtt = []; passColorFmts = [];
      const ca = tColors.map((id, k) => {
        const t = texOf(id);
        passAtt.push(id);
        passColorFmts.push(t ? t.format : G.fmt);
        if (k === 0) { passW = t ? t.w : G.w; passH = t ? t.h : G.h; }
        return { view: t ? t.att : swapView, loadOp: clearC[k] ? 'clear' : 'load', clearValue: clearC[k] || [0, 0, 0, 0], storeOp: 'store' };
      });
      const desc = { colorAttachments: ca };
      passDepthFmt = '';
      if (tDepth) {
        const t = G.texs[tDepth];
        if (t) {
          passAtt.push(tDepth); passDepthFmt = t.format;
          if (!tColors.length) { passW = t.w; passH = t.h; }
          desc.depthStencilAttachment = { view: t.att, depthLoadOp: clearD !== null ? 'clear' : 'load', depthClearValue: clearD === null ? 1 : clearD, depthStoreOp: 'store' };
          if (clearD !== null) t.dirty = true;
        }
      }
      pass = enc.beginRenderPass(desc);
      clearC = []; clearD = null;
      curGP = null; cbDirty = true; tableDirty = true; ibDirty = true; vpDirty = true;
      for (let k = 0; k < 4; k++) vbDirty[k] = true;
    }

    function preDraw(at) {
      if (!pass) beginPass(at);
      const p = G.pipes[pipeId];
      if (!p) return false;
      const strides = [];
      for (let s = 0; s < p.nslots; s++) strides.push(vb[s] ? vb[s][3] : 0);
      const gp = variant(p, strides, passColorFmts, passDepthFmt);
      if (!gp) return false;
      if (gp !== curGP) { pass.setPipeline(gp); curGP = gp; }
      if (vpDirty) {
        const x = Math.max(0, Math.min(vp[0], passW - 1)), y = Math.max(0, Math.min(vp[1], passH - 1));
        pass.setViewport(x, y, Math.max(1, Math.min(vp[2], passW - x)), Math.max(1, Math.min(vp[3], passH - y)), 0, 1);
        const sx = Math.max(0, Math.min(sc[0], passW)), sy = Math.max(0, Math.min(sc[1], passH));
        pass.setScissorRect(sx, sy, Math.max(0, Math.min(sc[2], passW - sx)), Math.max(0, Math.min(sc[3], passH - sy)));
        vpDirty = false;
      }
      if (cbDirty) { pass.setBindGroup(0, G.bg0, cb); cbDirty = false; }
      if (tableDirty) { pass.setBindGroup(1, group1(table)); tableDirty = false; }
      for (let s = 0; s < p.nslots; s++) if (vbDirty[s] && vb[s]) { const b = G.bufs[vb[s][0]]; if (b) pass.setVertexBuffer(s, b.buf, vb[s][1], Math.min(vb[s][2], b.size - vb[s][1])); vbDirty[s] = false; }
      if (p.dt && p.dw && tDepth && G.texs[tDepth]) G.texs[tDepth].dirty = true;
      return true;
    }

    let i = cmdPtr >> 2;
    const end = i + ncmd;
    while (i < end) {
      const op = H[i];
      switch (op) {
        case 1: pipeId = H[i + 1]; i += 2; break;
        case 2: { const idx = H[i + 1], off = H[i + 3]; const b = idx === 3 ? 2 : idx; if (b <= 2) { cb[b] = H[i + 2] === 1 ? off : 0; cbDirty = true; } i += 4; break; }
        case 3: table = H[i + 1]; tableDirty = true; i += 2; break;
        case 4: { const s = H[i + 1]; vb[s] = [H[i + 2], H[i + 3], H[i + 4], H[i + 5]]; vbDirty[s] = true; i += 6; break; }
        case 5: ib = [H[i + 1], H[i + 2], H[i + 3], H[i + 4]]; ibDirty = true; i += 5; break;
        case 6:
          if (preDraw(i)) pass.draw(H[i + 1], H[i + 2], H[i + 3], H[i + 4]);
          i += 5; break;
        case 7:
          if (preDraw(i) && ib) {
            if (ibDirty) { const b = G.bufs[ib[0]]; if (b) pass.setIndexBuffer(b.buf, ib[3] === 16 ? 'uint16' : 'uint32', ib[1], Math.min(ib[2], b.size - ib[1])); ibDirty = false; }
            pass.drawIndexed(H[i + 1], H[i + 2], H[i + 3], H[i + 4] | 0, H[i + 5]);
          }
          i += 6; break;
        case 8: endPass(); clearC[0] = [F[i + 1], F[i + 2], F[i + 3], F[i + 4]]; i += 5; break;
        case 9: endPass(); clearD = F[i + 1]; i += 2; break;
        case 10: vp = [F[i + 1], F[i + 2], F[i + 3], F[i + 4]]; vpDirty = true; i += 5; break;
        case 11: sc = [H[i + 1], H[i + 2], H[i + 3], H[i + 4]]; vpDirty = true; i += 5; break;
        case 12: {
          const n = H[i + 1];
          // flush pending clears on the old targets
          if (!pass && (clearC.length || clearD !== null)) { beginPass(i); }
          endPass();
          tColors = []; for (let k = 0; k < n; k++) tColors.push(H[i + 2 + k]);
          tDepth = H[i + 2 + n];
          i += 3 + n; break;
        }
        default: i += 1; break;
      }
    }
    if (!pass && (clearC.length || clearD !== null)) beginPass(end);
    endPass();
    dev.queue.submit([enc.finish()]);
    G.frame++;
  };

  return G;
})();

Module.preRun = Module.preRun || [];
Module.preRun.push(function () {
  addRunDependency('webgpu');
  SRG.init().then(() => removeRunDependency('webgpu')).catch(e => SRG.fail(e && e.message || e));
});
