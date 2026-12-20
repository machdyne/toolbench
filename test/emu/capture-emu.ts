// Toolbench capture in rp2040js (Toolbelt's tb-emu.ts: the boot ROM, the
// flash), with a USB host for its two serial ports, speaking SUMP on the
// second as sigrok's "ols" driver does, and a signal on the PMOD's pins:
// an 8-bit counter on GPIO12-19 (channels 0-7), one step every 10 us.
//
//   - two serial ports; the console answers (plain text);
//   - ID ("1ALS") and the metadata (name, 8 probes, memory, 100 MHz);
//   - a capture without a trigger at 1 MHz: the counter, oldest last;
//   - a capture with a two-stage trigger (channel 3 low, then high: its
//     rising edge), the trigger where the delay count puts it;
//   - a slow capture (1 kHz: the loop program), the counter's steps;
//   - the console's settings, saved, and still there after a restart.
//
// rp2040js runs at 125 MHz whatever clk_sys is set to (emu-pio.ts): a
// "1 MHz" capture (100 cycles a sample) samples every 800 ns here.
import { Board, loadUF2 } from './tb-emu.js';
import { MultiCDC } from './bridge-mcdc.js';
import { pioOnTheClock } from './emu-pio.js';

let fails = 0;
function check(ok: boolean, what: string) { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fails++; }

const STEP_NS = 10000;          // the counter's step
const b = new Board();
let usb!: MultiCDC;
let count = -1;

b.onBoot = () => {
  const mcu: any = b.sim.rp2040;
  pioOnTheClock(b, (ns: number) => {
    const v = Math.floor(ns / STEP_NS) & 0xff;
    if (v === count) return;
    count = v;
    for (let k = 0; k < 8; k++) mcu.gpio[12 + k].setInputValue(((v >> k) & 1) === 1);
  });
  count = -1;
  usb = new MultiCDC(mcu.usbCtrl);
  b.cdc = usb as any;
};

loadUF2(process.env.CAPTURE_UF2!, b.flash);
b.start();
b.run(3000, () => usb.configured && usb.idle);
check(usb.configured && usb.ports.length === 2, `two serial ports (${usb.ports.length})`);

const con = () => usb.ports[0].rx;
b.run(4000, () => con().includes('> '));
check(con().includes('Toolbench capture 1.0 on Werkzeug') && con().includes('Channels       8'),
  'the console: plain text, the settings');

// ---- SUMP ----

const sump = (bytes: number[]) => usb.write(1, String.fromCharCode(...bytes));
const long = (cmd: number, v: number) => sump([cmd, v & 0xff, (v >>> 8) & 0xff, (v >>> 16) & 0xff, (v >>> 24) & 0xff]);
const rx = () => usb.ports[1].rx;
const clear = () => { usb.ports[1].rx = ''; };

sump([0, 0, 0, 0, 0]);
clear();
sump([0x02]);
b.run(500, () => rx().length >= 4);
check(rx() === '1ALS', `ID: ${JSON.stringify(rx())}`);

clear();
sump([0x04]);
b.run(500, () => rx().endsWith('\x00') && rx().length > 30);
const meta = Buffer.from(rx(), 'latin1');
const name = meta.subarray(1, meta.indexOf(0, 1)).toString();
let at = meta.indexOf(0, 1) + 1;
at = meta.indexOf(0, at + 1) + 1;           // past the version
const u32 = (i: number) => meta.readUInt32BE(i);
check(name === 'Toolbench capture' && meta[at] === 0x20 && u32(at + 1) === 8 && meta[at + 5] === 0x21 &&
      u32(at + 6) === 196608 && meta[at + 10] === 0x23 && u32(at + 11) === 100000000,
      `metadata: ${name}, ${u32(at + 1)} probes, ${u32(at + 6)} bytes, ${u32(at + 11)} Hz`);

// a capture as sigrok sets one up
function capture(divider: number, samples: number, delay: number, stages: number[][]): number[] | null {
  sump([0, 0, 0, 0, 0]);
  for (let i = 0; i < 4; i++) {
    const [mask, value, config] = stages[i] ?? [0, 0, i << 16];
    long(0xc0 + 4 * i, mask); long(0xc1 + 4 * i, value); long(0xc2 + 4 * i, config);
  }
  long(0x80, divider);
  long(0x81, ((delay / 4 - 1) << 16) | (samples / 4 - 1));
  long(0x82, 0x38);                         // groups 1-3 off: 8 channels
  clear();
  sump([0x01]);
  b.run(60000, () => rx().length >= samples);
  if (rx().length !== samples) return null;
  // newest first: reverse
  return [...Buffer.from(rx(), 'latin1')].reverse();
}

// without a trigger, 1 MHz (800 ns here): the counter steps every 12.5 samples
let s = capture(99, 1024, 1024, []);
check(s !== null, 'no trigger, 1 MHz: 1024 samples came');
if (s) {
  let steps = 0, bad = 0, run = 0, maxrun = 0;
  for (let i = 1; i < s.length; i++) {
    if (s[i] === s[i - 1]) { run++; continue; }
    if (s[i] !== ((s[i - 1] + 1) & 0xff)) bad++;
    maxrun = Math.max(maxrun, run); run = 0; steps++;
  }
  check(bad === 0 && steps >= 78 && steps <= 84 && maxrun <= 13,
    `  the counter: ${steps} steps of +1, none other (${bad}), at most ${maxrun + 1} samples each`);
}

// a two-stage trigger: channel 3 low, then high; 512 samples, 256 after it
s = capture(99, 512, 256, [[0x08, 0x00, 0 << 16], [0x08, 0x08, 1 << 16 | 1 << 27]]);
check(s !== null, 'trigger (channel 3 rising), 1 MHz: 512 samples came');
if (s) {
  const t = 512 - 256;
  check((s[t] & 8) !== 0 && (s[t - 1] & 8) === 0, `  the trigger at sample ${t}: ${s[t - 1]} then ${s[t]}`);
  let bad = 0;
  for (let i = 1; i < s.length; i++) if (s[i] !== s[i - 1] && s[i] !== ((s[i - 1] + 1) & 0xff)) bad++;
  check(bad === 0, '  the counter around it, unbroken');
}

// slow: 1 kHz (100000 cycles a sample: the loop program); 800 us here, 80 steps
s = capture(99999, 16, 16, []);
check(s !== null, 'no trigger, 1 kHz (the loop): 16 samples came');
if (s) {
  const d = s.slice(1).map((v, i) => (v - s![i] + 256) & 0xff);
  check(d.every((x) => x >= 79 && x <= 81), `  the counter: ${d.join(' ')} a sample (80)`);
}

// 100 MHz (8 ns here), a trigger only after the ring went round: the counter
// first reads 0xA0 at 1.6 ms, 200000 samples in; the ring holds 196608
s = capture(0, 8192, 4096, [[0xff, 0xa0, 1 << 27]]);
check(s !== null, 'trigger after the ring wrapped, 100 MHz: 8192 samples came');
if (s) {
  const t = 8192 - 4096;
  // 8 ns a sample is more than the CPU's trigger scan keeps up with: it
  // skips ahead (docs/capture.md), so this level trigger (== 0xA0) may
  // match inside the run of 0xA0 rather than at its first sample
  check(s[t] === 0xa0 && (s[t - 1] === 0x9f || s[t - 1] === 0xa0),
    `  the trigger at sample ${t}: ${s[t - 1].toString(16)} then ${s[t].toString(16)} (${s[t - 1] === 0x9f ? 'the edge' : 'inside the run'})`);
  let bad = 0;
  for (let i = 1; i < s.length; i++) if (s[i] !== s[i - 1] && s[i] !== ((s[i - 1] + 1) & 0xff)) bad++;
  check(bad === 0, '  the counter around it, unbroken');
}
usb.write(0, 'show\r');
b.run(1000, () => con().includes('Captured'));
check(/Captured 8192 samples at 100 MHz; the trigger at sample 4096/.test(con()), 'the console: what was captured');

// ---- the console: a setting, kept through a restart ----
usb.write(0, 'channels 16\r');
b.run(1000, () => con().includes('> ') && con().includes('board\'s own'));
check(con().includes('GPIO20, the board\'s own'), 'channels 16 from GPIO12: refused, with why');
usb.ports[0].rx = '';
usb.write(0, 'first 0\rchannels 16\rsave\r');
b.run(3000, () => con().includes('Kept'));
check(con().includes('Kept'), 'first 0, channels 16, save');
const boots = b.boots;
b.resetPin();
b.run(6000, () => b.boots > boots && usb.configured && usb.idle);
b.run(4000, () => con().includes('> '));
check(con().includes('Channels       16') && con().includes('GPIO0 (IO 1)'), 'after a restart: 16 channels from GPIO0');
usb.ports[1].rx = '';
sump([0, 0, 0, 0, 0, 0x04]);
b.run(500, () => rx().length > 30);
check(Buffer.from(rx(), 'latin1').includes(Buffer.from([0x20, 0, 0, 0, 16])), '  the metadata says 16 probes');

console.log(fails ? `${fails} FAILED` : 'capture emulator test: all passed');
process.exit(fails ? 1 : 0);
