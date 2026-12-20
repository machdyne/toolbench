// Toolbench gen in rp2040js (Toolbelt's tb-emu.ts), with a USB host for
// its console, and a wire from output A (GPIO19, PMOD 1) to the counter's
// input (GPIO15, PMOD 3):
//
//   - output A at 1 kHz, 50 %, measured on the pin;
//   - the counter (0.1 s gate) reads it back: frequency and duty;
//   - `out a 10k 25`: the pin, and the counter, follow;
//   - output B on GPIO17 at 2 kHz;
//   - off: the pin let go.
//
// Two rp2040js (a4068f7b) faults met here: the B input's edges dropped
// (corrected below, in the test), and a stopped PWM counter restarted by a
// write of its divider (gen writes the divider first, as the chip allows).
// rp2040js runs at 125 MHz, as the firmware's clk_sys (gen keeps the default).
import { Board, loadUF2 } from './tb-emu.js';
import { MultiCDC } from './bridge-mcdc.js';
import { GPIOPinState } from '../src/gpio-pin.js';

let fails = 0;
function check(ok: boolean, what: string) { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fails++; }

const A = 19, B = 17, CNT = 15;
const b = new Board();
let usb!: MultiCDC;
const edges: Record<number, { t: number; v: boolean }[]> = { [A]: [], [B]: [] };

b.onBoot = () => {
  const mcu: any = b.sim.rp2040;
  // rp2040js (a4068f7b) tests `gpioDirection && 1 << index` where it means
  // `gpioDirection & (1 << index)`: a PWM B input's edges are dropped once any
  // PWM pin is an output. The same function, with `&`:
  mcu.pwm.gpioOnInput = function (index: number) {
    if (this.gpioDirection & (1 << index)) return;
    for (const ch of this.channels) if (ch.pinB1 === index || ch.pinB2 === index) ch.gpioBChanged();
  };
  usb = new MultiCDC(mcu.usbCtrl);
  b.cdc = usb as any;
  mcu.gpio[CNT].setInputValue(false);
  for (const g of [A, B]) {
    mcu.gpio[g].addListener((v: GPIOPinState) => {
      const high = v === GPIOPinState.High;
      const e = edges[g];
      if (e.length && e[e.length - 1].v === high) return;
      e.push({ t: b.sim.clock.nanos, v: high });
      if (g === A) mcu.gpio[CNT].setInputValue(high);     // the wire
    });
  }
};

// a pin's frequency and duty, from its edges since `from`
function measure(g: number, from: number) {
  const e = edges[g].filter((x) => x.t >= from);
  const rises = e.filter((x) => x.v).map((x) => x.t);
  if (rises.length < 3) return { hz: 0, duty: 0, n: rises.length };
  const per = (rises[rises.length - 1] - rises[0]) / (rises.length - 1);
  let high = 0, count = 0;
  for (let i = 0; i + 1 < e.length; i++) if (e[i].v) { high += e[i + 1].t - e[i].t; count++; }
  return { hz: 1e9 / per, duty: (100 * high) / count / per, n: rises.length };
}
const near = (x: number, want: number, tol: number) => Math.abs(x - want) <= tol * want;

loadUF2(process.env.GEN_UF2!, b.flash);
b.start();
b.run(3000, () => usb.configured && usb.idle);
check(usb.configured && usb.ports.length === 1, `a serial port (${usb.ports.length})`);
const con = () => usb.ports[0].rx;
b.run(4000, () => con().includes('> '));
check(con().includes('Toolbench gen 1.0 on Werkzeug') && con().includes('GPIO19 (PMOD 1)'), 'the console: plain text, the settings');

let t0 = b.sim.clock.nanos;
b.run(10, () => false);
let m = measure(A, t0);
check(near(m.hz, 1000, 0.001) && near(m.duty, 50, 0.01), `output A: ${m.hz.toFixed(2)} Hz, ${m.duty.toFixed(2)} % high (1 kHz, 50 %)`);

usb.ports[0].rx = '';
usb.write(0, 'gate 100ms\r');
b.run(500, () => /Counter on GPIO15 \(PMOD 3\): [0-9.]+ [kM]?Hz.*high/.test(con()));
usb.ports[0].rx = '';
usb.write(0, 'show\r');
b.run(500, () => con().includes('Counter on'));
let cm = /Counter on GPIO15 \(PMOD 3\): ([0-9.]+) (k?)Hz, period [^,]+, ([0-9.]+) % high/.exec(con());
let hz = cm ? parseFloat(cm[1]) * (cm[2] ? 1000 : 1) : 0;
check(cm !== null && near(hz, 1000, 0.002) && Math.abs(parseFloat(cm[3]) - 50) < 1, `the counter: ${cm ? cm[0].slice(28) : con().slice(0, 300)}`);

usb.ports[0].rx = '';
usb.write(0, 'out a 10k 25\r');
b.run(300, () => con().includes('> '));
t0 = b.sim.clock.nanos;
b.run(2, () => false);
m = measure(A, t0);
check(near(m.hz, 10000, 0.001) && near(m.duty, 25, 0.02), `out a 10k 25: ${m.hz.toFixed(1)} Hz, ${m.duty.toFixed(2)} % high`);
b.run(400, () => false);
usb.ports[0].rx = '';
usb.write(0, 'show\r');
b.run(500, () => con().includes('Counter on'));
cm = /Counter on GPIO15 \(PMOD 3\): ([0-9.]+) (k?)Hz, period [^,]+, ([0-9.]+) % high/.exec(con());
hz = cm ? parseFloat(cm[1]) * (cm[2] ? 1000 : 1) : 0;
check(cm !== null && near(hz, 10000, 0.002) && Math.abs(parseFloat(cm[3]) - 25) < 1, `  the counter follows: ${cm ? cm[0].slice(28) : '?'}`);

usb.ports[0].rx = '';
usb.write(0, 'out b 2k\r');
b.run(300, () => con().includes('> '));
t0 = b.sim.clock.nanos;
b.run(5, () => false);
m = measure(B, t0);
check(near(m.hz, 2000, 0.001) && near(m.duty, 50, 0.01), `out b 2k: output B ${m.hz.toFixed(2)} Hz on GPIO17`);

usb.write(0, 'out b off\r');
b.run(300, () => false);
const mcu: any = b.sim.rp2040;
check(mcu.gpio[B].value >= GPIOPinState.Input, 'out b off: GPIO17 let go');

console.log(fails ? `${fails} FAILED` : 'gen emulator test: all passed');
process.exit(fails ? 1 : 0);
