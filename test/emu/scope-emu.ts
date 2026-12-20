// Toolbench scope in rp2040js (Toolbelt's tb-emu.ts), with a USB host for
// its two serial ports, and a signal on ADC0 (GPIO26, IO 15):
//
//   - a 1 kHz square, 0.5 to 2.5 V: the measurements on the console;
//   - the samples port: the header, 1440 samples, the trigger at sample 360,
//     the period (100 samples at 100 kS/s);
//   - a sine at 2.5 kHz, 1.65 ± 1.2 V, falling trigger at 2 V: the frequency,
//     the trigger on a falling crossing;
//   - rate 10k: the period in samples follows;
//   - W: the big view, as ASCII on a plain console.
//
// rp2040js's ADC (a4068f7b) takes a conversion every divider/48 µs; scope
// sets the divider to 48 MHz / rate - 1, so its rate is 0.2 % fast at
// 100 kS/s (the chip's is exact). The checks allow 1 %.
import { Board, loadUF2 } from './tb-emu.js';
import { MultiCDC } from './bridge-mcdc.js';

let fails = 0;
function check(ok: boolean, what: string) { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fails++; }

const raw = (mv: number) => Math.max(0, Math.min(4095, Math.round((mv * 4096) / 3300)));
let wave = (ns: number) => (Math.floor(ns / 500000) % 2 ? 500 : 2500);      // 1 kHz square: high, then low
const b = new Board();
let usb!: MultiCDC;

b.onBoot = () => {
  const mcu: any = b.sim.rp2040;
  usb = new MultiCDC(mcu.usbCtrl);
  b.cdc = usb as any;
  const adc = mcu.adc;
  const read = adc.onADCRead;
  adc.onADCRead = (ch: number) => {
    adc.channelValues[ch] = ch === 0 ? raw(wave(b.sim.clock.nanos)) : 0;
    read(ch);
  };
};

loadUF2(process.env.SCOPE_UF2!, b.flash);
b.start();
b.run(3000, () => usb.configured && usb.idle);
check(usb.configured && usb.ports.length === 2, `two serial ports (${usb.ports.length})`);
const con = () => usb.ports[0].rx;
b.run(4000, () => con().includes('> '));
check(con().includes('Toolbench scope 1.0 on Werkzeug') && con().includes('Input          ADC0 (GPIO26)'), 'the console: plain text, the settings');

function show(): string {
  usb.ports[0].rx = '';
  usb.write(0, 'show\r');
  b.run(500, () => /min [0-9.]+ V/.test(con()) && con().includes('> '));
  return con();
}
let s = show();
check(/min 0\.5\d V  max 2\.50 V  mean 1\.\d\d V  p-p (1\.9\d|2\.00) V  1\.00\d kHz/.test(s), `the measurements: ${(/min .*/.exec(s) || [''])[0]}`);
check(s.includes('ADC0 (IO 15), 14.4 ms across, rising at 1.65 V: triggered'), 'triggered, rising at 1.65 V');

// the samples port
function capture(): { head: string; v: number[] } {
  usb.ports[1].rx = '';
  usb.lines(1, true, true);
  b.run(3000, () => {
    const t = usb.ports[1].rx;
    const h = t.indexOf('# scope');
    return h >= 0 && t.slice(h).split('\r\n').length > 1442;
  });
  usb.lines(1, false, false);
  const t = usb.ports[1].rx;
  const lines = t.slice(t.indexOf('# scope')).split('\r\n');
  return { head: lines[0], v: lines.slice(1, 1441).map(Number) };
}
function crossings(v: number[], level: number, rising: boolean) {
  const at: number[] = [];
  for (let i = 1; i < v.length; i++)
    if (rising ? v[i - 1] < level && v[i] >= level : v[i - 1] > level && v[i] <= level) at.push(i);
  return at;
}
let c = capture();
check(c.head === '# scope ADC0 100000 S/s 1440 samples mV rising', `the header: ${c.head}`);
check(c.v.length === 1440 && c.v.every((x) => Number.isInteger(x) && x >= 480 && x <= 2520), `1440 samples, 0.5 to 2.5 V (${c.v.length})`);
let up = crossings(c.v, 1650, true);
check(up.includes(360), `the trigger at sample 360 (rising at ${up.slice(0, 5).join(', ')})`);
let per = (up[up.length - 1] - up[0]) / (up.length - 1);
check(Math.abs(per - 100) <= 1, `the period: ${per.toFixed(2)} samples (100)`);

// a sine, a falling trigger at 2 V
wave = (ns: number) => 1650 + 1200 * Math.sin((2 * Math.PI * 2500 * ns) / 1e9);
usb.write(0, 'trigger falling\r');
b.run(300, () => false);
usb.write(0, 'level 2000\r');
b.run(300, () => false);
s = show();
const hz = /p-p [0-9.]+ V  ([0-9.]+) kHz/.exec(s);
check(hz !== null && Math.abs(parseFloat(hz[1]) - 2.5) <= 0.025 && /min 0\.4\d V  max 2\.8\d V/.test(s), `a 2.5 kHz sine: ${(/min .*/.exec(s) || [''])[0]}`);
check(s.includes('falling at 2.00 V: triggered'), 'triggered, falling at 2 V');
c = capture();
check(c.head.endsWith(' falling'), `the header: ${c.head}`);
const down = crossings(c.v, 2000, false);
check(down.includes(360), `the trigger at sample 360 (falling at ${down.slice(0, 4).join(', ')})`);

// a slower rate: 10 kS/s, 40 samples a period
usb.write(0, 'rate 10k\r');
b.run(500, () => false);
c = capture();
up = crossings(c.v, 1650, true);
per = (up[up.length - 1] - up[0]) / (up.length - 1);
check(c.head.startsWith('# scope ADC0 10000 S/s') && Math.abs(per - 4) <= 0.05, `rate 10k: ${per.toFixed(3)} samples a period (4)`);
usb.write(0, 'rate 100k\r');
b.run(300, () => false);

// W: the big view, ASCII on a plain console
usb.ports[0].rx = '';
usb.write(0, 'w\r');
b.run(500, () => con().includes('any key: back'));
// 17 rows, the bottom one the 0 V line ('_' where the trace is not)
const rows = con().split('\r\n').filter((l) => /^[ #_]{72}$/.test(l));
check(rows.length === 17 && rows.filter((l) => l.includes('#')).length >= 12 && rows[16].includes('_'), `W: 17 rows of plot (${rows.length})`);
check(con().includes('3.30 V at the top, 0.00 V at the bottom'), 'W: the scale');

console.log(fails ? `${fails} FAILED` : 'scope emulator test: all passed');
process.exit(fails ? 1 : 0);
