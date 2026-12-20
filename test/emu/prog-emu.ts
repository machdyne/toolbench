// Toolbench prog in rp2040js (Toolbelt's tb-emu.ts), with a USB host for
// its two serial ports, speaking serprog on the second as flashrom does,
// and an SPI NOR flash (W25Q80-like, 1 MB) on the PMOD's top row: CS on
// GPIO19 (PMOD 1), MOSI 17 (PMOD 2), MISO 15 (PMOD 3), SCK 13 (PMOD 4).
//
//   - two serial ports; the console answers;
//   - flashrom's start: sync, the queries, the bus, the clock, the pins;
//   - the JEDEC ID; a 4 KB read; erase, program a page, read it back;
//   - the clock as set (the time between SCK's edges); mode 0;
//   - the pins let go afterwards; the console's `id`.
import { Board, loadUF2 } from './tb-emu.js';
import { MultiCDC } from './bridge-mcdc.js';
import { pioOnTheClock } from './emu-pio.js';
import { GPIOPinState } from '../src/gpio-pin.js';

let fails = 0;
function check(ok: boolean, what: string) { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fails++; }

const CS = 19, MOSI = 17, MISO = 15, SCK = 13;
const SIZE = 1 << 20;
const mem = new Uint8Array(SIZE);
for (let i = 0; i < SIZE; i++) mem[i] = (i * 13 + (i >> 8)) & 0xff;

// ---- the flash ----
const fl = { sel: false, bit: 0, inb: 0, n: 0, cmd: 0, addr: 0, wel: false, outb: 0xff, edges: [] as number[], cpolErr: 0 };
const b = new Board();
let usb!: MultiCDC;

function flashByte(v: number): number {
  const i = fl.n++;
  if (i === 0) {
    fl.cmd = v; fl.addr = 0;
    if (v === 0x06) fl.wel = true;
    if (v === 0x04) fl.wel = false;
    return v === 0x9f ? 0xef : v === 0x05 ? (fl.wel ? 0x02 : 0) : 0xff;
  }
  switch (fl.cmd) {
    case 0x9f: return i === 1 ? 0x40 : i === 2 ? 0x14 : 0xff;
    case 0x05: return fl.wel ? 0x02 : 0;
    case 0x03: case 0x02: case 0x20:
      if (i <= 3) {
        fl.addr = (fl.addr << 8) | v;
        if (i === 3 && fl.cmd === 0x20 && fl.wel) { mem.fill(0xff, fl.addr & ~0xfff, (fl.addr & ~0xfff) + 4096); fl.wel = false; }
        if (i === 3 && fl.cmd === 0x03) return mem[fl.addr % SIZE];
        return 0xff;
      }
      if (fl.cmd === 0x03) return mem[(fl.addr + i - 3) % SIZE];
      if (fl.cmd === 0x02 && fl.wel) {
        const a = (fl.addr & ~0xff) | ((fl.addr + i - 4) & 0xff);
        mem[a] &= v;
      }
      return 0xff;
  }
  return 0xff;
}

function setMiso() {
  const mcu: any = b.sim.rp2040;
  mcu.gpio[MISO].setInputValue(fl.sel ? ((fl.outb >> (7 - fl.bit)) & 1) === 1 : true);
}

b.onBoot = () => {
  const mcu: any = b.sim.rp2040;
  pioOnTheClock(b);
  usb = new MultiCDC(mcu.usbCtrl);
  b.cdc = usb as any;
  mcu.gpio[MISO].setInputValue(true);
  mcu.gpio[CS].addListener((v: GPIOPinState) => {
    const sel = v === GPIOPinState.Low;
    if (sel === fl.sel) return;
    fl.sel = sel;
    if (sel) {
      fl.bit = 0; fl.inb = 0; fl.n = 0; fl.outb = 0xff;
      if (mcu.gpio[SCK].value === GPIOPinState.High) fl.cpolErr++;      // mode 0: SCK low at select
    } else if (fl.cmd === 0x02) fl.wel = false;
    setMiso();
  });
  mcu.gpio[SCK].addListener((v: GPIOPinState, old: GPIOPinState) => {
    if (!fl.sel) return;
    if (v === GPIOPinState.High && old !== GPIOPinState.High) {
      fl.edges.push(b.sim.clock.nanos);
      fl.inb = (fl.inb << 1) | (mcu.gpio[MOSI].value === GPIOPinState.High ? 1 : 0);
      if (++fl.bit === 8) {
        fl.outb = flashByte(fl.inb & 0xff);
        fl.bit = 0; fl.inb = 0;
      }
    } else if (v === GPIOPinState.Low) {
      setMiso();
    }
  });
};

loadUF2(process.env.PROG_UF2!, b.flash);
b.start();
b.run(3000, () => usb.configured && usb.idle);
check(usb.configured && usb.ports.length === 2, `two serial ports (${usb.ports.length})`);
const con = () => usb.ports[0].rx;
b.run(4000, () => con().includes('> '));
check(con().includes('Toolbench prog 1.0 on Werkzeug') && con().includes('GPIO19 (PMOD 1)'), 'the console: plain text, the pins');
const pinsLetGo = () => [CS, SCK, MOSI].every((g) => ((b.sim.rp2040 as any).gpio[g].value >= GPIOPinState.Input));
check(pinsLetGo(), 'the pins are inputs until flashrom starts');

// ---- flashrom's side ----
const rx = () => Buffer.from(usb.ports[1].rx, 'latin1');
function cmd(bytes: number[], expect: number, ms = 2000): Buffer {
  usb.ports[1].rx = '';
  usb.write(1, String.fromCharCode(...bytes));
  b.run(ms, () => usb.ports[1].rx.length >= expect);
  return rx();
}
const le24 = (n: number) => [n & 0xff, (n >> 8) & 0xff, (n >> 16) & 0xff];
function spiop(w: number[], rlen: number, ms = 5000): Buffer {
  const r = cmd([0x13, ...le24(w.length), ...le24(rlen), ...w], 1 + rlen, ms);
  return r;
}

let r = cmd([0x10], 2);
check(r[0] === 0x15 && r[1] === 0x06, 'sync: NAK ACK');
r = cmd([0x01], 3);
check(r[0] === 0x06 && r[1] === 1, 'interface version 1');
r = cmd([0x02], 33);
check(r.length === 33 && (r[1 + 0x13 / 8 | 0] & (1 << (0x13 % 8))) !== 0, 'the command map has SPI operations');
r = cmd([0x03], 17);
check(r.subarray(1, 15).toString() === 'Toolbench prog', `the name: ${r.subarray(1, 15).toString()}`);
r = cmd([0x05, 0x12, 0x08], 3);
check(r[0] === 0x06 && r[1] === 0x08 && r[2] === 0x06, 'bus types: SPI, and set');
r = cmd([0x14, ...le24(2000000), 0], 5);
const hz = r.readUInt32LE(1);
check(r[0] === 0x06 && hz <= 2000000 && hz > 1900000, `the clock: asked 2 MHz, got ${hz} Hz`);
r = cmd([0x15, 1], 1);
check(r[0] === 0x06, 'pins on');

r = spiop([0x9f], 3);
check(r[0] === 0x06 && r[1] === 0xef && r[2] === 0x40 && r[3] === 0x14, `JEDEC ID: ${[...r.subarray(1, 4)].map((x) => x.toString(16)).join(' ')}`);
check(fl.cpolErr === 0, 'mode 0: SCK low when the chip is selected');

fl.edges = [];
r = spiop([0x03, 0, 0x10, 0], 4096, 20000);
let same = r.length === 4097 && r[0] === 0x06;
for (let i = 0; same && i < 4096; i++) if (r[1 + i] !== mem[0x1000 + i]) same = false;
check(same, 'a 4 KB read at 0x1000: the flash\'s bytes');
// the clock: time between rising edges within a byte (between bytes there can be a pause)
const d: number[] = [];
for (let i = 1; i < fl.edges.length; i++) d.push(fl.edges[i] - fl.edges[i - 1]);
d.sort((x, y) => x - y);
const med = d[d.length >> 1];
check(Math.abs(med - 1e9 / hz) < 1e9 / hz * 0.05, `  SCK's period ${med} ns (${Math.round(1e9 / med)} Hz)`);

spiop([0x06], 0);
spiop([0x20, 0, 0, 0], 0);
r = spiop([0x05], 1);
check(mem[0] === 0xff && mem[4095] === 0xff && r[1] === 0, 'write enable, erase the first 4 KB, status: done');
const page = Array.from({ length: 256 }, (_, i) => (255 - i) ^ 0x5a);
spiop([0x06], 0);
r = spiop([0x02, 0, 0, 0, ...page], 0, 10000);
check(r[0] === 0x06 && mem[0] === page[0] && mem[255] === page[255], 'program a page');
r = spiop([0x03, 0, 0, 0], 256, 10000);
check(r.length === 257 && page.every((v, i) => r[1 + i] === v), 'read it back');

r = cmd([0x15, 0], 1);
check(r[0] === 0x06 && pinsLetGo(), 'pins off: let go');

// the console's own `id`
usb.ports[0].rx = '';
usb.write(0, 'id\r');
b.run(2000, () => con().includes('JEDEC'));
check(con().includes('JEDEC ID EF 40 14 (Winbond, 1 MB?)'), 'the console: `id` reads EF 40 14 (Winbond)');
check(pinsLetGo(), '  and lets go of the pins again');

console.log(fails ? `${fails} FAILED` : 'prog emulator test: all passed');
process.exit(fails ? 1 : 0);
