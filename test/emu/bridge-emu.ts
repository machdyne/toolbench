// Toolbench bridge in rp2040js (Toolbelt's tb-emu.ts: the boot ROM, the
// flash, restarts), with a USB host for all five serial ports and wires on
// the board's pins.
//
//   - the five ports enumerate; the console answers (plain text: this
//     terminal does not answer ui = auto's questions);
//   - ports 1 and 4 (PIO, on the PMOD rows) wired to each other: data both
//     ways, at 115200 8N1 and at 9600 7E1 set by the computer;
//   - port 2 (UART0 on IO 1, 2): data both ways through the emulator's UART;
//   - the settings kept in flash through a restart.
import { Board, loadUF2 } from './tb-emu.js';
import { MultiCDC } from './bridge-mcdc.js';
import { GPIOPinState } from '../src/gpio-pin.js';

let fails = 0;
function check(ok: boolean, what: string) { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fails++; }

// ---- the board ----

const uf2 = process.env.BRIDGE_UF2!;
const b = new Board();
let usb!: MultiCDC;
const uart0: number[] = [];

// a wire from an output pin to an input pin; inputs idle high
function wire(from: number, to: number) {
  const mcu = b.sim.rp2040;
  mcu.gpio[to].setInputValue(true);
  mcu.gpio[from].addListener((v: GPIOPinState) => mcu.gpio[to].setInputValue(v !== GPIOPinState.Low));
}

// rp2040js runs PIO from a timer of its own, as fast as it can and without
// the clock dividers: here it runs with the simulated clock instead, each
// state machine at clk_sys / its divider, so UART timing is as on the chip
function pioOnTheClock() {
  const mcu: any = b.sim.rp2040, clock: any = b.sim.clock;
  const acc = [new Float64Array(4), new Float64Array(4)];
  for (const pio of mcu.pio) { pio.run = () => {}; pio.stopped = true; }
  const tick = clock.tick.bind(clock);
  clock.tick = (ns: number) => {
    tick(ns);
    const cycles = ns / 8;                  // 125 MHz
    mcu.pio.forEach((pio: any, n: number) => {
      pio.machines.forEach((m: any, k: number) => {
        if (!m.enabled) return;
        const div = (m.clockDivInt || 65536) + m.clockDivFrac / 256;
        acc[n][k] += cycles / div;
        // an instruction takes 1 + its delay cycles (rp2040js counts them in
        // m.cycles); a waiting one, a cycle at a time
        while (acc[n][k] >= 1) {
          const c0 = m.cycles;
          m.step();
          const used = m.cycles - c0;
          acc[n][k] -= used > 0 ? used : 1;
        }
      });
      pio.checkChangedPins();
    });
  };
}

b.onBoot = () => {
  pioOnTheClock();
  usb = new MultiCDC(b.sim.rp2040.usbCtrl);
  b.cdc = usb as any;
  const mcu = b.sim.rp2040;
  for (const g of [15, 14, 1, 5]) mcu.gpio[g].setInputValue(true);
  wire(17, 14);       // port 1 TX (PMOD 2) to port 4 RX (PMOD 9)
  wire(16, 15);       // port 4 TX (PMOD 8) to port 1 RX (PMOD 3)
  mcu.uart[0].onByte = (v: number) => uart0.push(v);
};

loadUF2(uf2, b.flash);
b.start();
b.run(3000, () => usb.configured && usb.idle);
check(usb.configured && usb.ports.length === 5, `five serial ports (${usb.ports.length})`);

// the console: nobody answers ui = auto, so plain text
const con = () => usb.ports[0].rx;
b.run(4000, () => con().includes('> '));
check(con().includes('Toolbench bridge') && con().includes('on Werkzeug'), 'the console (plain text: no answers)');
check(con().includes('port 1 (ACM1) on: tx GPIO17 (PMOD 2), rx GPIO15 (PMOD 3)') && con().includes('on PIO0'),
      'port 1: the PMOD top row, in PIO');

function command(s: string) {
  usb.ports[0].rx = '';
  usb.write(0, s + '\r');
  b.run(1500, () => con().includes('> '));
  return con();
}

let r = command('port 4 on');
r = command('port 2 on');
r = command('show');
check(r.includes('port 4 (ACM4) on') && r.includes('port 2 (ACM2) on') && r.includes('on UART0'), 'ports 2 and 4 on: UART0, PIO');

// ports 1 and 4, wired to each other, both ways
function through(from: number, to: number, s: string, ms = 300) {
  usb.ports[to].rx = '';
  usb.write(from, s);
  b.run(ms, () => usb.ports[to].rx.length >= s.length);
  return usb.ports[to].rx;
}
r = through(1, 4, 'Hello, PIO UART!');
check(r === 'Hello, PIO UART!', `ACM1 to ACM4 through the wire, 115200 8N1: "${r}"`);
r = through(4, 1, 'and back');
check(r === 'and back', `ACM4 to ACM1: "${r}"`);
const all = Array.from({ length: 256 }, (_, i) => String.fromCharCode(i)).join('');
r = through(1, 4, all, 800);
check(r === all, `all 256 byte values (${r.length})`);

// the computer sets 9600 7E1 on both: the bridge follows
usb.lineCoding(1, 9600, 7, 2, 1);
usb.lineCoding(4, 9600, 7, 2, 1);
b.run(200, () => usb.idle);
r = command('show');
check(r.includes('9600 7E1') && (r.match(/9600 7E1/g) ?? []).length === 2, 'the computer\'s 9600 7E1, on ports 1 and 4');
r = through(1, 4, '7 bits, even', 1000);
check(r === '7 bits, even', `ACM1 to ACM4 at 9600 7E1: "${r}"`);

// port 2: UART0
uart0.length = 0;
usb.write(2, 'to UART0');
b.run(200, () => uart0.length >= 8);
check(Buffer.from(uart0).toString() === 'to UART0', `ACM2 to UART0: "${Buffer.from(uart0).toString()}"`);
usb.ports[2].rx = '';
for (const c of 'from UART0') b.sim.rp2040.uart[0].feedByte(c.charCodeAt(0));
b.run(200, () => usb.ports[2].rx.length >= 10);
check(usb.ports[2].rx === 'from UART0', `UART0 to ACM2: "${usb.ports[2].rx}"`);

// DTR on a pin (low: asserted), and RTS/CTS flow control in software
// (PIO): nothing goes out while CTS is high
r = command('port 1 dtr 26 flow rtscts');
const g = (n: number) => b.sim.rp2040.gpio[n].value;
usb.lines(1, false, true);
b.run(50, () => usb.idle);
const dtrOff = g(26);
usb.lines(1, true, true);
b.run(50, () => usb.idle);
check(dtrOff === GPIOPinState.High && g(26) === GPIOPinState.Low, 'DTR on GPIO26: high, then low when the computer sets it');
check(g(13) === GPIOPinState.Low, 'RTS (GPIO13) low: room to receive');
b.sim.rp2040.gpio[19].setInputValue(true);                 // CTS high: stop
r = through(1, 4, 'held', 50);
check(r === '', `CTS high: nothing sent ("${r}")`);
b.sim.rp2040.gpio[19].setInputValue(false);                // CTS low: go
b.run(100, () => usb.ports[4].rx.length >= 4);
check(usb.ports[4].rx === 'held', `CTS low: sent ("${usb.ports[4].rx}")`);
r = command('port 1 flow none dtr -');

// the full screen: a terminal that answers ui = auto's questions
usb.ports[0].rx = '';
usb.write(0, 'ui auto\r');
b.run(1000, () => usb.ports[0].rx.includes('\x1b[6n'));
usb.write(0, '\x1b[1;1R\x1b[1;2R\x1b[>41;390;0c\x1b[?64;1;2c');
b.run(1000, () => usb.ports[0].rx.includes('UART ports') && usb.ports[0].rx.includes('help'));
const scr = usb.ports[0].rx;
check(scr.includes('TOOLBENCH') && scr.includes('UART ports') && scr.includes('\x1b[0;40;37m\x1b[48;5;16;38;5;250m\x1b[25m'),
      'the full screen, in 256 colours, after the answers');
usb.ports[0].rx = '';
usb.write(0, '\x1b[B\x1b[B ');                             // port 3, on
b.run(500, () => usb.ports[0].rx.includes('UART1'));
r = command(':port 3 off');
usb.write(0, ':ui plain\r');
b.run(500);

// no Toolbelt here
r = command('toolbelt');
check(r.includes('Toolbelt is not on this board'), 'toolbelt: not here');

// kept through a restart
r = command('save');
check(r.includes('Kept'), 'save');
b.resetPin();
b.run(3000, () => usb.configured && usb.idle);
b.run(4000, () => con().includes('> '));
r = command('show');
// (the speed: the computer's again, 115200 8N1, as this host opens every port)
check(r.includes('port 2 (ACM2) on') && r.includes('port 4 (ACM4) on') && r.includes('on UART0'),
      'after a restart: the kept settings');
r = through(4, 1, 'still wired');
check(r === 'still wired', `and the ports run: "${r}"`);

console.log(fails ? `${fails} FAILED` : 'bridge emulator test: all passed');
process.exit(fails ? 1 : 0);
