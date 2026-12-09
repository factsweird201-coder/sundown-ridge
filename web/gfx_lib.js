// Emscripten --js-library: C entry points forwarding to the SRG backend (web/gfx.js)
// plus the browser-side helpers for fonts, audio and saves.
addToLibrary({
  sr_gfx_configure: function (w, h) { SRG.configure(w, h); },
  sr_create_buffer: function (ptr, size) { return SRG.createBuffer(ptr, size); },
  sr_create_texture: function (w, h, d, is3d, fmt, mips, layers, ptr, bpp, pitch) { return SRG.createTexture(w, h, d, is3d, fmt, mips, layers, ptr, bpp, pitch); },
  sr_create_target: function (w, h, fmt) { return SRG.createTarget(w, h, fmt); },
  sr_destroy_texture: function (id) { SRG.destroyTexture(id); },
  sr_destroy_buffer: function (id) { SRG.destroyBuffer(id); },
  sr_create_pipeline: function (json) { return SRG.createPipeline(json); },
  sr_submit: function (c, nc, t, nt, s, ns, u, nu) { SRG.submit(c, nc, t, nt, s, ns, u, nu); },
});
addToLibrary({
  sr_font_atlas: function (o, aw, ah, g, lh, p0, p1) { SRP.fontAtlas(o, aw, ah, g, lh, p0, p1); },
  sr_text_raster: function (t, px, bold, o, max) { return SRP.textRaster(t, px, bold, o, max); },
  sr_audio_init: function () { SRP.audioInit(); },
  sr_audio_buffer: function (id, p, n, r) { SRP.audioBuffer(id, p, n, r); },
  sr_audio_play: function (id, v, p, pan) { SRP.audioPlay(id, v, p, pan); },
  sr_audio_loop: function (id, v) { SRP.audioLoop(id, v); },
  sr_persist: function (p) { SRP.persist(p); },
});
addToLibrary({
  sr_screenshot: function () {
    // the WebGPU canvas is readable until this task ends
    Module.canvas.toBlob(b => { if (b) fetch('shot', { method: 'POST', body: b }).catch(() => {}); }, 'image/png');
  },
});
