/* bridge.js — Glue minimal (<150 lignes) entre studio.wasm (UI+DSP C), Canvas, Web Audio et SSE */
(async () => {
  const cv = document.getElementById('cv');
  const ctx = cv.getContext('2d', { alpha: false });
  const fbInput = document.getElementById('fb');
  const sendFb = document.getElementById('sendFb');
  const undoBtn = document.getElementById('undoBtn');
  const gate = document.getElementById('gate');
  const authForm = document.getElementById('authForm');
  const tokInput = document.getElementById('tok');
  const gerr = document.getElementById('gerr');

  const enc = new TextEncoder();
  const dec = new TextDecoder();

  const wasmRes = await fetch('/studio.wasm');
  const wasmBytes = await wasmRes.arrayBuffer();
  const { instance } = await WebAssembly.instantiate(wasmBytes, {});
  const W = instance.exports;

  let fbW = 420, fbH = 700, imgData = null;
  let audioCtx = null, workletNode = null, audioReady = false;
  let lastRev = 0, pushTimer = null, sse = null;

  function resize() {
    const r = cv.getBoundingClientRect();
    const dpr = Math.min(window.devicePixelRatio || 1, 1.5);
    fbW = Math.max(240, Math.min(1280, Math.floor(r.width * dpr)));
    fbH = Math.max(240, Math.min(960, Math.floor(r.height * dpr)));
    cv.width = fbW;
    cv.height = fbH;
    W.wasm_resize(fbW, fbH);
    imgData = ctx.createImageData(fbW, fbH);
  }

  W.wasm_init(420, 700, 44100);
  resize();
  window.addEventListener('resize', resize);

  function exportJsonBytes() {
    const len = W.wasm_export_json();
    return new Uint8Array(W.memory.buffer, W.wasm_io_ptr(), len).slice();
  }

  function loadJsonBytes(bytes) {
    const cap = W.wasm_io_cap();
    const n = Math.min(bytes.length, cap - 1);
    new Uint8Array(W.memory.buffer, W.wasm_io_ptr(), n).set(bytes.subarray(0, n));
    W.wasm_load_json(n);
    try {
      const obj = JSON.parse(dec.decode(bytes.subarray(0, n)));
      if (obj.rev) lastRev = obj.rev;
      if (typeof obj.feedback === 'string' && document.activeElement !== fbInput) fbInput.value = obj.feedback;
    } catch (_) {}
    if (workletNode && audioReady) workletNode.port.postMessage({ type: 'state', jsonBytes: bytes });
  }

  async function ensureAudio() {
    if (audioCtx) {
      if (audioCtx.state === 'suspended') {
        try { await audioCtx.resume(); } catch (_) {}
      }
      return;
    }
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) return;
    audioCtx = new AC();
    if (audioCtx.audioWorklet) {
      try {
        await audioCtx.audioWorklet.addModule('/worklet.js');
        workletNode = new AudioWorkletNode(audioCtx, 'studio-audio', { numberOfOutputs: 1, outputChannelCount: [2] });
        workletNode.port.onmessage = (ev) => {
          const m = ev.data;
          if (m.type === 'ready') {
            audioReady = true;
            workletNode.port.postMessage({ type: 'play', playing: W.wasm_get_playing() });
          } else if (m.type === 'ph') {
            W.wasm_set_playhead(m.playing, m.bar, m.step, m.vul, m.vur);
          }
        };
        workletNode.connect(audioCtx.destination);
        workletNode.port.postMessage({ type: 'init', wasmBytes, jsonBytes: exportJsonBytes() });
        return;
      } catch (_) {
        workletNode = null;
      }
    }
    /* Fallback ScriptProcessor (HTTP local ou WebView restreint) */
    const sp = audioCtx.createScriptProcessor(1024, 0, 2);
    sp.onaudioprocess = (ev) => {
      const l = ev.outputBuffer.getChannelData(0), r = ev.outputBuffer.getChannelData(1);
      const ptr = W.wasm_render_audio(l.length);
      const buf = new Float32Array(W.memory.buffer, ptr, l.length * 2);
      l.set(buf.subarray(0, l.length));
      r.set(buf.subarray(l.length, l.length * 2));
    };
    sp.connect(audioCtx.destination);
  }

  function schedulePush() {
    const bytes = exportJsonBytes();
    if (workletNode && audioReady) workletNode.port.postMessage({ type: 'state', jsonBytes: bytes });
    if (pushTimer) clearTimeout(pushTimer);
    pushTimer = setTimeout(async () => {
      pushTimer = null;
      const payload = exportJsonBytes();
      const res = await fetch('/api/state', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: payload
      });
      if (res.status === 401) gate.classList.add('show');
    }, 90);
  }

  function mapCoords(ev) {
    const r = cv.getBoundingClientRect();
    return [
      Math.floor((ev.clientX - r.left) * (fbW / r.width)),
      Math.floor((ev.clientY - r.top) * (fbH / r.height))
    ];
  }

  let pointerDown = false;
  cv.addEventListener('pointerdown', (ev) => {
    ev.preventDefault();
    try { cv.setPointerCapture(ev.pointerId); } catch (_) {}
    pointerDown = true;
    const [x, y] = mapCoords(ev);
    W.wasm_pointer(0, x, y);
    const playChanged = W.wasm_take_play_dirty();
    if (playChanged && workletNode && audioReady) {
      workletNode.port.postMessage({ type: 'play', playing: W.wasm_get_playing() });
    }
    if (W.wasm_take_dirty()) schedulePush();
    ensureAudio();
  });

  cv.addEventListener('pointermove', (ev) => {
    if (!pointerDown) return;
    ev.preventDefault();
    const [x, y] = mapCoords(ev);
    W.wasm_pointer(1, x, y);
    if (W.wasm_take_dirty()) schedulePush();
  });

  const endPtr = (ev) => {
    if (!pointerDown) return;
    pointerDown = false;
    const [x, y] = mapCoords(ev);
    W.wasm_pointer(2, x, y);
    if (W.wasm_take_dirty()) schedulePush();
  };
  cv.addEventListener('pointerup', endPtr);
  cv.addEventListener('pointercancel', endPtr);

  async function sendFeedback() {
    const text = fbInput.value.trim();
    const res = await fetch('/api/patch', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ op: 'set_feedback', text })
    });
    if (res.status === 401) gate.classList.add('show');
    fbInput.blur();
  }
  sendFb.addEventListener('click', sendFeedback);
  fbInput.addEventListener('keydown', (e) => { if (e.key === 'Enter') sendFeedback(); });
  undoBtn.addEventListener('click', async () => {
    const res = await fetch('/api/undo', { method: 'POST' });
    if (res.status === 401) gate.classList.add('show');
  });

  function connectSSE() {
    if (sse) sse.close();
    sse = new EventSource('/api/events');
    sse.addEventListener('state', (ev) => {
      const bytes = enc.encode(ev.data);
      loadJsonBytes(bytes);
    });
    sse.onerror = () => { /* EventSource reconnecte tout seul */ };
  }

  async function pullState() {
    const res = await fetch('/api/state');
    if (res.status === 401) { gate.classList.add('show'); return false; }
    if (!res.ok) return false;
    gate.classList.remove('show');
    const buf = new Uint8Array(await res.arrayBuffer());
    loadJsonBytes(buf);
    connectSSE();
    return true;
  }

  authForm.addEventListener('submit', async (ev) => {
    ev.preventDefault();
    gerr.textContent = '';
    const res = await fetch('/api/auth', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ token: tokInput.value.trim() })
    });
    if (res.ok) {
      tokInput.value = '';
      await pullState();
    } else {
      gerr.textContent = 'Jeton invalide.';
    }
  });

  function frame() {
    const ptr = W.wasm_render_frame();
    const src = new Uint8ClampedArray(W.memory.buffer, ptr, fbW * fbH * 4);
    imgData.data.set(src);
    ctx.putImageData(imgData, 0, 0);
    requestAnimationFrame(frame);
  }
  requestAnimationFrame(frame);

  /* Si #token=... est passé une fois dans l'URL, échange contre le cookie et nettoie l'URL */
  if (location.hash.startsWith('#token=')) {
    const t = decodeURIComponent(location.hash.slice(7));
    history.replaceState(null, '', location.pathname);
    await fetch('/api/auth', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ token: t })
    });
  }
  await pullState();
})();
