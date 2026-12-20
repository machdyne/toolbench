// Toolbench probe in rp2040js (Toolbelt's tb-emu.ts), with a USB host for
// its console and its CMSIS-DAP v2 interface (packets, as OpenOCD and
// probe-rs send them), and an SWD target modelled bit by bit on the IO
// header: SWCLK GPIO0 (IO 1), SWDIO GPIO3 (IO 4), nRESET GPIO2 (IO 3). The
// target: a DP (DPIDR 0x0BC11477, power-up, SELECT, RDBUFF) and a MEM-AP
// (IDR, CSW, TAR, DRW, with posted reads) on RAM and a Cortex-M0+ CPUID.
//
//   - a console and a vendor interface; the console answers;
//   - Info; Connect; the clock; a line reset and JTAG-to-SWD;
//   - DPIDR; power-up; the AP's IDR; the CPUID; RAM written and read
//     back in blocks; WAIT retried; nRESET; SWCLK's period as set;
//   - each response its own packet; the console's `idcode`.
import { Board, loadUF2 } from './tb-emu.js';
import { MultiCDC } from './bridge-mcdc.js';
import { pioOnTheClock } from './emu-pio.js';
import { GPIOPinState } from '../src/gpio-pin.js';

let fails = 0;
function check(ok: boolean, what: string) { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fails++; }

const SWCLK = 0, SWDIO = 3, NRESET = 2;

// ---- the target ----
const ram = new Uint32Array(1024);          // at 0x20000000
const tg = { ctrl: 0, select: 0, apLast: 0, csw: 0, tar: 0, waits: 0, edges: [] as number[], requests: 0, protoErr: 0 };
function memRead(a: number) { a >>>= 0; return a === 0xe000ed00 ? 0x410cc601 : (a >= 0x20000000 && a < 0x20001000 ? ram[(a - 0x20000000) >> 2] : 0); }
function apReg(addr: number) {
  switch (addr) {
    case 0x00: return tg.csw;
    case 0x04: return tg.tar;
    case 0x0c: { const v = memRead(tg.tar); if (((tg.csw >> 4) & 3) === 1) tg.tar = (tg.tar + 4) >>> 0; return v; }
    case 0xfc: return 0x04770031;
  }
  return 0;
}
// a transfer, once the request is in: the ACK, and for reads the data
function access(ap: number, rnw: number, a: number, wdata?: number): { ack: number; data?: number } {
  tg.requests++;
  if (tg.waits > 0) { tg.waits--; return { ack: 2 }; }
  if (!ap) {
    if (rnw) {
      const v = a === 0 ? 0x0bc11477 : a === 4 ? (tg.ctrl | ((tg.ctrl & 0x50000000) << 1)) >>> 0 : a === 0xc ? tg.apLast : 0;
      return { ack: 1, data: v };
    }
    if (wdata !== undefined) { if (a === 4) tg.ctrl = wdata; if (a === 8) tg.select = wdata; }
    return { ack: 1 };
  }
  const addr = (tg.select & 0xf0) | a;
  if (rnw) { const v = tg.apLast; tg.apLast = apReg(addr) >>> 0; return { ack: 1, data: v }; }
  if (wdata !== undefined) {
    if (addr === 0x00) tg.csw = wdata;
    else if (addr === 0x04) tg.tar = wdata;
    else if (addr === 0x0c) { const t = tg.tar >>> 0; if (t >= 0x20000000 && t < 0x20001000) ram[(t - 0x20000000) >> 2] = wdata; if (((tg.csw >> 4) & 3) === 1) tg.tar = (tg.tar + 4) >>> 0; }
  }
  return { ack: 1 };
}

// what happens at each SWCLK rising edge: 'H' the host drives (read it),
// 'T' the target drives (its bit), 'Z' turnaround
type Act = { k: 'H' | 'T' | 'Z'; v?: number };
let acts: Act[] = [];
let state: 'idle' | 'hdr' | 'wdata' = 'idle';
let ready = false, ones = 0, bits: number[] = [], req = { ap: 0, rnw: 0, a: 0 };
const parity = (v: number) => { let p = 0; for (let i = 0; i < 32; i++) p ^= (v >>> i) & 1; return p; };

function hostBit(b: number) {
  ones = b ? ones + 1 : 0;
  if (ones >= 50) { state = 'idle'; ready = false; bits = []; acts = []; return; }      // a line reset
  if (state === 'idle') {
    if (!b) { ready = true; return; }
    if (!ready) return;
    state = 'hdr'; bits = [1];
    return;
  }
  bits.push(b);
  if (state === 'hdr' && bits.length === 8) {
    const [st, ap, rnw, a2, a3, par, stop, park] = bits;
    if (st !== 1 || stop !== 0 || park !== 1 || par !== ((ap ^ rnw ^ a2 ^ a3) & 1)) {
      tg.protoErr++; state = 'idle'; ready = false; return;
    }
    req = { ap, rnw, a: (a2 << 2) | (a3 << 3) };
    if (rnw) {
      const r = access(ap, rnw, req.a);
      acts.push({ k: 'Z' });
      for (let i = 0; i < 3; i++) acts.push({ k: 'T', v: (r.ack >> i) & 1 });
      if (r.ack === 1) {
        for (let i = 0; i < 32; i++) acts.push({ k: 'T', v: (r.data! >>> i) & 1 });
        acts.push({ k: 'T', v: parity(r.data!) }, { k: 'Z' });
      } else acts.push({ k: 'Z' });
      state = 'idle'; ready = true;
    } else {
      // a write: the ACK now (WAIT is decided before the data comes)
      if (tg.waits > 0) {
        tg.waits--; tg.requests++;
        acts.push({ k: 'Z' }, { k: 'T', v: 0 }, { k: 'T', v: 1 }, { k: 'T', v: 0 }, { k: 'Z' });
        state = 'idle'; ready = true;
      } else {
        acts.push({ k: 'Z' }, { k: 'T', v: 1 }, { k: 'T', v: 0 }, { k: 'T', v: 0 }, { k: 'Z' });
        state = 'wdata'; bits = [];
      }
    }
    return;
  }
  if (state === 'wdata' && bits.length === 33) {
    let v = 0;
    for (let i = 0; i < 32; i++) v |= bits[i] << i;
    v >>>= 0;
    if (bits[32] !== parity(v)) tg.protoErr++;
    else access(req.ap, 0, req.a, v);
    state = 'idle'; ready = true;
  }
}

const b = new Board();
let usb!: MultiCDC;

b.onBoot = () => {
  const mcu: any = b.sim.rp2040;
  pioOnTheClock(b);
  usb = new MultiCDC(mcu.usbCtrl);
  b.cdc = usb as any;
  mcu.gpio[SWDIO].setInputValue(true);
  mcu.gpio[NRESET].setInputValue(true);
  mcu.gpio[SWCLK].addListener((v: GPIOPinState, old: GPIOPinState) => {
    if (v !== GPIOPinState.High || old === GPIOPinState.High) return;
    tg.edges.push(b.sim.clock.nanos);
    const a = acts.shift();
    if (!a || a.k === 'H') hostBit(mcu.gpio[SWDIO].value === GPIOPinState.High ? 1 : 0);
    // the next edge's bit, set now (the host reads it at that edge)
    const n = acts[0];
    mcu.gpio[SWDIO].setInputValue(n && n.k === 'T' ? n.v === 1 : true);
  });
};

loadUF2(process.env.PROBE_UF2!, b.flash);
b.start();
b.run(3000, () => usb.configured && usb.idle);
check(usb.configured && usb.ports.length === 2 && !usb.ports[0].vendor && usb.ports[1].vendor,
  `a serial port and a vendor interface (${usb.ports.map((p) => (p.vendor ? 'vendor' : 'cdc')).join(', ')})`);
const con = () => usb.ports[0].rx;
b.run(4000, () => con().includes('> '));
check(con().includes('Toolbench probe 1.0 on Werkzeug') && con().includes('GPIO0 (IO 1)'), 'the console: plain text, the pins');

// ---- the host: a command packet, its response packet ----
const DAP = 1;
function dap(cmd: number[], ms = 3000): Buffer {
  const p = usb.ports[DAP];
  const before = p.packets.length;
  usb.packet(DAP, cmd);
  b.run(ms, () => p.packets.length > before);
  return p.packets.length > before ? p.packets[p.packets.length - 1] : Buffer.alloc(0);
}
const w32 = (v: number) => [v & 0xff, (v >>> 8) & 0xff, (v >>> 16) & 0xff, (v >>> 24) & 0xff];

let r = dap([0x00, 0x02]);
check(r[0] === 0 && r.subarray(2, 2 + r[1] - 1).toString() === 'Toolbench probe CMSIS-DAP', `Info: product: ${r.subarray(2, 2 + r[1] - 1).toString()}`);
r = dap([0x00, 0xf0]);
check(r.length === 3 && r[2] === 1, 'Info: SWD');
r = dap([0x00, 0xff]);
check(r[2] === 64 && r[3] === 0, 'Info: 64-byte packets');
r = dap([0x02, 0x01]);
check(r[0] === 2 && r[1] === 1, 'Connect: SWD');
r = dap([0x11, ...w32(1000000)]);
check(r[0] === 0x11 && r[1] === 0, 'SWJ_Clock 1 MHz');
r = dap([0x04, 0, 100, 0, 0, 0]);
check(r[0] === 0x04 && r[1] === 0, 'TransferConfigure');
dap([0x12, 51, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x07]);
dap([0x12, 16, 0x9e, 0xe7]);
dap([0x12, 51, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0x07]);
r = dap([0x12, 8, 0x00]);
check(r[0] === 0x12 && r[1] === 0, 'line reset, JTAG to SWD, line reset, idle');
// (the switch sequence itself reads as nonsense requests to an SWD target: from here on, none)
const errorsBefore = tg.protoErr;

tg.edges = [];
r = dap([0x05, 0, 1, 0x02]);
check(r.length === 7 && r[1] === 1 && r[2] === 1 && r.readUInt32LE(3) === 0x0bc11477, `DPIDR: ${r.length === 7 ? r.readUInt32LE(3).toString(16) : r.toString('hex')}`);
const d = tg.edges.slice(1).map((t, i) => t - tg.edges[i]).sort((x, y) => x - y);
const med = d[d.length >> 1];
check(Math.abs(med - 1000) < 60, `  SWCLK's period ${med} ns (1 MHz asked)`);

r = dap([0x05, 0, 2, 0x04, ...w32(0x50000000), 0x06]);
check(r[1] === 2 && r[2] === 1 && r.readUInt32LE(3) === 0xf0000000, 'power-up: CTRL/STAT acks');
r = dap([0x05, 0, 2, 0x08, ...w32(0xf0), 0x0f]);
check(r[1] === 2 && r.readUInt32LE(3) === 0x04770031, 'the AP\'s IDR (bank 0xF; a posted read, then RDBUFF)');
r = dap([0x05, 0, 4, 0x08, ...w32(0), 0x01, ...w32(0x23000012), 0x05, ...w32(0xe000ed00), 0x0f]);
check(r[1] === 4 && r[2] === 1 && r.readUInt32LE(3) === 0x410cc601, 'the CPUID through the MEM-AP: Cortex-M0+');

// RAM: 14 words in a block, then back
dap([0x05, 0, 1, 0x05, ...w32(0x20000100)]);
const words = Array.from({ length: 14 }, (_, i) => (0xc0de0000 + i * 0x1111) >>> 0);
r = dap([0x06, 0, 14, 0, 0x0d, ...words.flatMap(w32)]);
check(r[0] === 6 && r[1] === 14 && r[3] === 1 && ram[0x40] === words[0] && ram[0x4d] === words[13], 'TransferBlock: 14 words written');
dap([0x05, 0, 1, 0x05, ...w32(0x20000100)]);
r = dap([0x06, 0, 14, 0, 0x0f]);
check(r.length === 4 + 56 && r[1] === 14 && words.every((v, i) => r.readUInt32LE(4 + 4 * i) === v), 'TransferBlock: read back');
check(tg.protoErr === errorsBefore, '  no parity or framing errors at the target');

// WAIT: the probe retries
tg.waits = 3;
r = dap([0x05, 0, 1, 0x02]);
check(r[1] === 1 && r[2] === 1 && r.readUInt32LE(3) === 0x0bc11477, 'WAIT three times: retried');

// nRESET low, then let go
r = dap([0x10, 0x00, 0x80, 0, 0, 0, 0]);
const mcu: any = b.sim.rp2040;
check(mcu.gpio[NRESET].value === GPIOPinState.Low, 'SWJ_Pins: nRESET low');
r = dap([0x10, 0x80, 0x80, 0, 0, 0, 0]);
check(mcu.gpio[NRESET].value !== GPIOPinState.Low && (r[1] & 0x80) !== 0, '  and let go');

// several commands in one packet; pipelined packets, each response its own
r = dap([0x7e, 2, 0x00, 0xfe, 0x05, 0, 1, 0x02]);
check(r[0] === 0x7e && r[1] === 2 && r[2] === 0 && r[4] === 4 && r[5] === 5 && r[7] === 1, 'ExecuteCommands: two in one');
const p = usb.ports[DAP], n0 = p.packets.length;
usb.packet(DAP, [0x00, 0x04]);
b.run(1000, () => p.packets.length > n0);
usb.packet(DAP, [0x00, 0x09]);
b.run(1000, () => p.packets.length > n0 + 1);
check(p.packets.length === n0 + 2 && p.packets[n0].subarray(2, 7).toString() === '2.1.0' && p.packets[n0 + 1].subarray(2, 5).toString() === '1.0',
  'one response per packet (the version, then the firmware\'s)');

r = dap([0x03]);
check(r[0] === 3 && mcu.gpio[SWCLK].value >= GPIOPinState.Input, 'Disconnect: the pins let go');

// the console's own idcode
usb.ports[0].rx = '';
usb.write(0, 'idcode\r');
b.run(3000, () => con().includes('DPIDR') || con().includes('No answer'));
check(con().includes('DPIDR 0x0BC11477: ARM, DPv1'), 'the console: `idcode` reads DPIDR 0x0BC11477');

console.log(fails ? `${fails} FAILED` : 'probe emulator test: all passed');
process.exit(fails ? 1 : 0);
