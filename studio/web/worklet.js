/* worklet.js — Pont Web Audio temps réel exécutant studio.wasm dans le thread audio */
class StudioAudioProcessor extends AudioWorkletProcessor {
  constructor() {
    super();
    this.wasm = null;
    this.tickCount = 0;
    this.port.onmessage = async (ev) => {
      const m = ev.data;
      if (m.type === 'init') {
        const { instance } = await WebAssembly.instantiate(m.wasmBytes, {});
        this.wasm = instance.exports;
        this.wasm.wasm_init(320, 320, sampleRate);
        if (m.jsonBytes) this.loadJson(m.jsonBytes);
        this.port.postMessage({ type: 'ready' });
      } else if (m.type === 'state' && this.wasm) {
        this.loadJson(m.jsonBytes);
      } else if (m.type === 'play' && this.wasm) {
        this.wasm.wasm_set_playing(m.playing ? 1 : 0);
      }
    };
  }

  loadJson(bytes) {
    const cap = this.wasm.wasm_io_cap();
    const n = Math.min(bytes.length, cap - 1);
    const dst = new Uint8Array(this.wasm.memory.buffer, this.wasm.wasm_io_ptr(), n);
    dst.set(bytes.subarray(0, n));
    this.wasm.wasm_load_json(n);
  }

  process(_inputs, outputs) {
    const out = outputs[0];
    if (!out || out.length === 0) return true;
    const l = out[0], r = out[1] || out[0];
    if (!this.wasm) {
      l.fill(0); if (r !== l) r.fill(0);
      return true;
    }
    const n = l.length;
    const ptr = this.wasm.wasm_render_audio(n);
    const buf = new Float32Array(this.wasm.memory.buffer, ptr, n * 2);
    l.set(buf.subarray(0, n));
    if (r !== l) r.set(buf.subarray(n, n * 2));

    this.tickCount++;
    if (this.tickCount >= 12) { /* ~30 Hz vers l'UI C */
      this.tickCount = 0;
      this.port.postMessage({
        type: 'ph',
        playing: this.wasm.wasm_get_playing(),
        bar: this.wasm.wasm_get_bar(),
        step: this.wasm.wasm_get_step(),
        vul: this.wasm.wasm_get_vu_l(),
        vur: this.wasm.wasm_get_vu_r()
      });
    }
    return true;
  }
}

registerProcessor('studio-audio', StudioAudioProcessor);
