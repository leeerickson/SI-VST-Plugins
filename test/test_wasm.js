// Checks the app modules (bin/wasm/*.wasm, built by wasm/build.sh): the interface, the parameter tables,
// that they process like the plugins (bypass, NaN safety, silence) and run far faster than real time,
// and that the Room EQ module measures and fits a room.
// Run: node test/test_wasm.js
'use strict';
const fs = require('fs'), path = require('path');
const root = path.join(__dirname, '..');
let failures = 0;
const check = (ok, what, v) => { console.log(`[${ok ? 'PASS' : 'FAIL'}] ${what.padEnd(58)} ${v === undefined ? '' : v}`); if (!ok) failures++; };
const ver = (() => { const s = fs.readFileSync(path.join(root, 'common/Version.hpp'), 'utf8'); const g = k => s.match(new RegExp(`SI_VERSION_${k} (\\d+)`))[1]; return `${g('MAJOR')}.${g('MINOR')}.${g('PATCH')}`; })();
const wasi = { wasi_snapshot_preview1: { fd_close: () => 0, fd_seek: () => 0, fd_write: () => 0, proc_exit: () => 0 } };

function load(file) {
  const inst = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(root, 'bin/wasm', file))), wasi);
  const e = inst.exports; if (e._initialize) e._initialize();
  const str = p => { const b = new Uint8Array(e.memory.buffer); let s = ''; while (b[p]) s += String.fromCharCode(b[p++]); return s; };
  const f32 = (p, n) => new Float32Array(e.memory.buffer, p, n);
  const params = []; for (let i = 0; i < e.si_param_count(); i++) params.push({ name: str(e.si_param_name(i)), symbol: str(e.si_param_symbol(i)), min: e.si_param_min(i), max: e.si_param_max(i), def: e.si_param_def(i), flags: e.si_param_flags(i) });
  const run = (L, R) => { // processes whole arrays in 128-sample blocks, like an AudioWorklet
    const oL = new Float32Array(L.length), oR = new Float32Array(L.length);
    for (let i = 0; i < L.length; i += 128) { const n = Math.min(128, L.length - i);
      f32(e.si_in(0), n).set(L.subarray(i, i + n)); f32(e.si_in(1), n).set(R.subarray(i, i + n)); e.si_process(n);
      oL.set(f32(e.si_out(0), n), i); oR.set(f32(e.si_out(1), n), i); }
    return [oL, oR];
  };
  return { e, str, params, run, sym: s => params.findIndex(p => p.symbol === s) };
}
const sine = (f, a, n, fs = 48000) => Float32Array.from({ length: n }, (_, i) => a * Math.sin(2 * Math.PI * f * i / fs));
const peak = a => a.reduce((m, v) => Math.max(m, Math.abs(v)), 0);
const finite = a => a.every(Number.isFinite);

for (const [file, id, count] of [['si-audio-fixer.wasm', 'si.audiofixer', null], ['si-mid-verb.wasm', 'si.midverb', 7]]) {
  console.log(`\n${file}`);
  const m = load(file), { e } = m;
  check(e.si_abi() === 1, 'interface version 1', e.si_abi());
  check(m.str(e.si_id()) === id, 'id', m.str(e.si_id()));
  check(m.str(e.si_version()) === ver, 'version matches common/Version.hpp', m.str(e.si_version()));
  check(m.params.length > 0 && (count == null || m.params.length === count), 'parameter count', m.params.length);
  check(m.params.every(p => p.min <= p.def && p.def <= p.max && p.symbol), 'every default inside its range');
  e.si_init(48000);
  const L = sine(220, 0.3, 48000 * 3), R = sine(330, 0.3, 48000 * 3);
  let [oL, oR] = m.run(L, R);
  check(finite(oL) && finite(oR) && peak(oL) > 0.05 && peak(oL) < 2, 'defaults: sound passes, finite (peak)', peak(oL).toFixed(3));
  // bypass crossfades to the untouched input
  e.si_bypass(1); [oL, oR] = m.run(L, R);
  const tail = 48000; let err = 0; for (let i = L.length - tail; i < L.length; i++) err = Math.max(err, Math.abs(oL[i] - L[i]), Math.abs(oR[i] - R[i]));
  check(err < 1e-6, 'bypass: output equals input', err);
  e.si_bypass(0);
  // NaN and out-of-range values are ignored or clamped
  for (let i = 0; i < m.params.length; i++) { e.si_set(i, NaN); }
  for (let i = 0; i < m.params.length; i++) if (!(m.params[i].flags & 4)) check(e.si_get(i) === m.params[i].def, `NaN -> default: ${m.params[i].symbol}`, e.si_get(i));
  const p0 = m.params.findIndex(p => !(p.flags & 4)); e.si_set(p0, 1e9); check(e.si_get(p0) === m.params[p0].max, 'too big -> clamped to max', e.si_get(p0));
  e.si_set(p0, m.params[p0].def);
  // silence after sound: no noise, and no slowdown while the tails die away (denormals)
  m.run(L, R); const z = new Float32Array(48000 * 10);
  let t0 = performance.now(); [oL] = m.run(z, z); const tz = performance.now() - t0;
  check(peak(oL.subarray(48000 * 9)) < 1e-4, 'silence in -> silence out (last second peak)', peak(oL.subarray(48000 * 9)).toExponential(1));
  t0 = performance.now(); m.run(L, R); m.run(L, R); m.run(L, R); m.run(L, R); m.run(L, R); m.run(L, R); m.run(L, R); m.run(L, R); m.run(L, R); m.run(L, R);
  const ts = performance.now() - t0;
  check(ts < 3000 && tz < 1500, '30 s of music + 10 s of silence well under real time (ms)', `${ts.toFixed(0)} + ${tz.toFixed(0)}`);
  // another sample rate
  e.si_init(44100); [oL] = m.run(sine(220, 0.3, 44100), sine(220, 0.3, 44100));
  check(finite(oL) && peak(oL) > 0.05, '44.1 kHz works', peak(oL).toFixed(3));
}

// Audio Fixer specifics: meters and Depth
{
  console.log('\nAudio Fixer meters and Depth');
  const m = load('si-audio-fixer.wasm'), { e } = m; e.si_init(48000);
  e.si_set(m.sym('b2_thr'), -30); e.si_set(m.sym('b2_ratio'), 4);
  m.run(sine(500, 0.5, 48000), sine(500, 0.5, 48000));
  check(e.si_get(m.sym('gr2')) > 3, 'gain-reduction meter reads (Low mid, dB)', e.si_get(m.sym('gr2')).toFixed(1));
  check(e.si_get(m.sym('lvl2')) > -40, 'band level meter reads (Low mid, dB)', e.si_get(m.sym('lvl2')).toFixed(1));
  check(e.si_get(m.sym('lufs')) > -40, 'loudness meter reads (LUFS)', e.si_get(m.sym('lufs')).toFixed(1));
  check(m.sym('depth') > 0, 'has the Depth parameter', m.sym('depth'));
}
{
  // Room EQ: the measurement tool module (no audio processing). A fake room with a +9 dB bump at 1 kHz is measured
  // and fitted; the fit must cut it. Buffer layouts are in wasm/RoomEqModule.cpp.
  console.log('\nsi-room-eq.wasm');
  const inst = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(path.join(root, 'bin/wasm/si-room-eq.wasm'))), wasi);
  const e = inst.exports; if (e._initialize) e._initialize();
  const str = p => { const b = new Uint8Array(e.memory.buffer); let s = ''; while (b[p]) s += String.fromCharCode(b[p++]); return s; };
  check(e.si_abi() === 1, 'interface version 1', e.si_abi());
  check(str(e.si_id()) === 'si.roomeq', 'id', str(e.si_id()));
  check(str(e.si_version()) === ver, 'version matches common/Version.hpp', str(e.si_version()));
  check(['rq_buf', 'rq_spec', 'rq_spec_part', 'rq_sweep', 'rq_analyse', 'rq_layout', 'rq_fit', 'rq_curve', 'rq_grid_freq'].every(k => typeof e[k] === 'function'), 'has the measurement and fit calls');
  const fs_ = 48000, G = e.rq_layout(15), L = i => e.rq_layout(i);
  const buf = n => new Float32Array(e.memory.buffer, e.rq_buf(n), n);
  const total = e.rq_spec(fs_, 3, -12), pre = e.rq_spec_part(0), sweepLen = e.rq_spec_part(1), gap = e.rq_spec_part(2);
  const sweep = new Float32Array(e.memory.buffer, e.rq_sweep(), sweepLen).slice();
  check(total > 0 && sweepLen > 0 && peak(sweep) > 0, 'makes the measurement sweep', `${sweepLen} samples`);
  const play = new Float32Array(total + 16);
  for (let c = 0; c < 2; c++) play.set(sweep.map(v => v * 0.5), pre + c * (sweepLen + gap) + 240);   // 5 ms away
  const w = 2 * Math.PI * 1000 / fs_, al = Math.sin(w) / 4, A = 10 ** (9 / 40);                     // peaking +9 dB, Q 2
  const b0 = 1 + al * A, b1 = -2 * Math.cos(w), b2 = 1 - al * A, a0 = 1 + al / A, a2 = 1 - al / A;
  const rec = new Float32Array(play.length); let x1 = 0, x2 = 0, y1 = 0, y2 = 0, seed = 7;
  for (let i = 0; i < play.length; i++) { const x = play[i], y = (b0 * x + b1 * x1 + b2 * x2 - b1 * y1 - a2 * y2) / a0;
    x2 = x1; x1 = x; y2 = y1; y1 = y; seed = (seed * 1103515245 + 12345) >>> 0; rec[i] = y + 1e-4 * (seed / 4294967296 - 0.5); }
  let b = buf(G + rec.length); b.fill(0, 0, G); b.set(rec, G);
  e.rq_analyse(rec.length, 0);
  let o = buf(3 + 2 * (6 + G));
  const ch = [0, 1].map(c => { const q = 3 + c * (6 + G); return { ok: o[q] > 0.5, ms: o[q + 1], pol: o[q + 2] < 0 ? -1 : 1, thd: o[q + 3], snr: Math.min(o[q + 4], o[q + 5]), db: o.slice(q + 6, q + 6 + G) }; });
  check(o[0] === 0 && ch.every(c => c.ok), 'analyses both speakers', `problem ${o[0]}`);
  check(ch.every(c => Math.abs(c.ms - 5) < 0.5), 'finds the arrival time', ch.map(c => c.ms.toFixed(2)).join(' / ') + ' ms');
  const spot = L(14), n = 16 + spot;
  b = buf(Math.max(n, L(13))); b.fill(0, 0, 16);
  b[0] = 40; b[1] = 16000; b[2] = 6; b[3] = 12; b[4] = 0; b[6] = 1; b[7] = 1;
  b.set(ch[0].db, 16); b.set(ch[1].db, 16 + G);
  const m = 16 + 2 * G; b[m] = ch[0].ms; b[m + 1] = ch[1].ms; b[m + 2] = ch[0].pol; b[m + 3] = ch[1].pol;
  b[m + 4] = ch[0].thd; b[m + 5] = ch[1].thd; b[m + 6] = ch[0].snr; b[m + 7] = ch[1].snr;
  const fitted = e.rq_fit(1, 0);
  o = buf(L(13));
  const pk = Array.from({ length: o[L(0)] }, (_, k) => { const q = L(1) + k * 3; return { f: o[q], g: o[q + 1], q: o[q + 2] }; });
  const cut = pk.find(p => p.f > 800 && p.f < 1250 && p.g < -5);
  check(fitted && !!cut, 'the fit cuts the 1 kHz bump', cut ? `${cut.f.toFixed(0)} Hz ${cut.g.toFixed(1)} dB` : JSON.stringify(pk));

  // Bass decay (1.12.0): a room mode at 50 Hz that rings for about 0.9 s. The analysis reports it, and with
  // Bass decay on the fit adds a filter for it and says how much shorter it rings. Off, nothing changes.
  {
    const fm = 50, t60 = 0.9, r = Math.exp(-6.91 / (t60 * fs_)), wm = 2 * Math.PI * fm / fs_;
    const rec2 = new Float32Array(play.length); let m1 = 0, m2 = 0; seed = 9;
    for (let i = 0; i < play.length; i++) { const y = play[i] * 0.5 + 0.004 * (2 * r * Math.cos(wm) * m1 - r * r * m2) / 0.004; // resonator
      const out = play[i] * 0.5 + 0.02 * y; m2 = m1; m1 = y; seed = (seed * 1103515245 + 12345) >>> 0; rec2[i] = out + 1e-4 * (seed / 4294967296 - 0.5); }
    let b2 = buf(G + rec2.length); b2.fill(0, 0, G); b2.set(rec2, G);
    e.rq_analyse(rec2.length, 0);
    const mo = L(19), MB = L(20), per = MB / 2;
    let o2 = buf(mo + MB);
    const an = Array.from(o2.slice(0, 3 + 2 * (6 + G))), modes = Array.from(o2.slice(mo, mo + MB));
    const nm = modes[0], found = Array.from({ length: nm }, (_, k) => ({ f: modes[1 + 3 * k], t: modes[2 + 3 * k] }));
    const near = found.find(m => Math.abs(m.f - fm) < 4);
    check(!!near && Math.abs(near.t - t60) < 0.25, 'the analysis reports the ringing 50 Hz mode', found.map(m => `${m.f.toFixed(1)} Hz ${m.t.toFixed(2)} s`).join(', '));
    const fitWith = decay => {
      const q2 = c => 3 + c * (6 + G);
      const n2 = 16 + spot + MB, bb = buf(Math.max(n2, L(13))); bb.fill(0, 0, 16);
      bb[0] = 25; bb[1] = 16000; bb[2] = 6; bb[3] = 12; bb[4] = 0; bb[6] = 1; bb[7] = 1; bb[9] = decay; bb[10] = decay >= 0 ? 1 : 0;
      for (let c = 0; c < 2; c++) bb.set(an.slice(q2(c) + 6, q2(c) + 6 + G), 16 + c * G);
      const mm = 16 + 2 * G; for (let c = 0; c < 2; c++) { bb[mm + c] = an[q2(c) + 1]; bb[mm + 2 + c] = an[q2(c) + 2] < 0 ? -1 : 1; bb[mm + 4 + c] = an[q2(c) + 3]; bb[mm + 6 + c] = Math.min(an[q2(c) + 4], an[q2(c) + 5]); }
      if (decay >= 0) bb.set(modes, 16 + spot);
      e.rq_fit(1, 0);
      const oo = buf(L(13)), d = L(18);
      return { pk: Array.from({ length: oo[L(0)] }, (_, k) => ({ f: oo[L(1) + k * 3], g: oo[L(1) + k * 3 + 1], q: oo[L(1) + k * 3 + 2] })),
        modeData: oo[d], fixes: Array.from({ length: oo[d + 1] }, (_, k) => ({ f: oo[d + 2 + k * 4], before: oo[d + 3 + k * 4], after: oo[d + 4 + k * 4] })) };
    };
    const off = fitWith(-1), on = fitWith(0.7);
    const fix = on.fixes.find(x => Math.abs(x.f - fm) < 4);
    check(on.modeData === 1 && !!fix && fix.after < fix.before * 0.7, 'with Bass decay on, the fit shortens it', fix ? `${fix.before.toFixed(2)} s to ${fix.after.toFixed(2)} s` : JSON.stringify(on.fixes));
    check(on.pk.some(p => Math.abs(p.f - fm) < 4 && p.q > 4), 'and its filter is among the correction filters', on.pk.filter(p => p.f < 80).map(p => `${p.f} Hz ${p.g} dB Q${p.q}`).join(', '));
    check(off.fixes.length === 0 && off.modeData === 0, 'an app that sends no modes (made for 1.11) gets no Bass decay', off.pk.length + ' filters');
  }

  // Surround Wrap (1.12.0): live processing through the effect interface
  {
    const pc = e.si_param_count(), syms = Array.from({ length: pc }, (_, i) => str(e.si_param_symbol(i)));
    check(['wrap', 'wraprear', 'wrapheight', 'spkangle', 'seat'].every(k => syms.includes(k)) && typeof e.si_process === 'function', 'has Surround Wrap and its settings', syms.join(' '));
    e.si_init(48000);
    const blocks = (Lsig, Rsig) => { const oL = new Float32Array(Lsig.length), oR = new Float32Array(Lsig.length);
      for (let i = 0; i < Lsig.length; i += 128) { const n = Math.min(128, Lsig.length - i);
        new Float32Array(e.memory.buffer, e.si_in(0), n).set(Lsig.subarray(i, i + n)); new Float32Array(e.memory.buffer, e.si_in(1), n).set(Rsig.subarray(i, i + n));
        e.si_process(n); oL.set(new Float32Array(e.memory.buffer, e.si_out(0), n), i); oR.set(new Float32Array(e.memory.buffer, e.si_out(1), n), i); }
      return [oL, oR]; };
    const N = 48000, a = sine(700, 0.3, N), b = sine(700, -0.3, N);
    let [l0] = blocks(a, b);
    check(l0.every((v, i) => Math.abs(v - a[i]) < 1e-6), 'off (the default), the sound passes untouched');
    e.si_set(syms.indexOf('wrap'), 100);
    blocks(a, b); const [l1, r1] = blocks(a, b);
    const diff = Math.max(...l1.map((v, i) => Math.abs(v - a[i])));
    check(diff > 0.02 && finite(l1) && finite(r1), 'on, the wide sound is wrapped around (the output changes)', diff.toFixed(3));
    const [lm, rm] = blocks(a, a);   // after the 16 ms filters have let go of the wide sound before it
    const mdev = Math.max(...lm.map((v, i) => i < 2000 ? 0 : Math.abs(v - a[i])), ...rm.map((v, i) => i < 2000 ? 0 : Math.abs(v - a[i])));
    check(mdev < 1e-4, 'centred (mono) sound is untouched', mdev.toExponential(1));
    const t0 = Date.now(); blocks(sine(300, 0.3, 48000 * 10), sine(500, 0.3, 48000 * 10)); const ms = Date.now() - t0;
    check(ms < 2500, 'runs far faster than real time', `${ms} ms for 10 s`);
  }
}
console.log(`\n${failures ? 'SOME TESTS FAILED' : 'ALL TESTS PASSED'} (${failures} failures)`);
process.exit(failures ? 1 : 0);
