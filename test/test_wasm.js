// Checks the app modules (bin/wasm/*.wasm, built by wasm/build.sh): the interface, the parameter tables,
// that they process like the plugins (bypass, NaN safety, silence) and run far faster than real time.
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
console.log(`\n${failures ? 'SOME TESTS FAILED' : 'ALL TESTS PASSED'} (${failures} failures)`);
process.exit(failures ? 1 : 0);
