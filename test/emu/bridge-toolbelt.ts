// Toolbench bridge under Toolbelt (rp2040js): Toolbelt installed, the
// bridge in its drive's apps/ as the default (timeout 0): Toolbelt starts
// it, it knows Toolbelt is there, and `toolbelt` on its console goes back
// to Toolbelt's menu.
import fs from 'fs';
import { Board, loadUF2 } from './tb-emu.js';
import { MultiCDC } from './bridge-mcdc.js';

let fails = 0;
function check(ok: boolean, what: string) { console.log((ok ? 'ok   ' : 'FAIL ') + what); if (!ok) fails++; }

const b = new Board();
let usb!: MultiCDC;
b.onBoot = () => { usb = new MultiCDC(b.sim.rp2040.usbCtrl); b.cdc = usb as any; };
b.flash.set(fs.readFileSync(process.env.TB_IMAGE!));     // a Toolbelt drive: apps/bridge.uf2, the default
loadUF2(process.env.TB_INSTALLER!, b.flash);
b.start();
b.run(20000, () => b.boots >= 3 && usb.configured && usb.ports.length === 5 && usb.idle);
check(usb.ports.length === 5, `Toolbelt started the bridge: five serial ports (boots ${b.boots})`);
b.run(4000, () => usb.ports[0].rx.includes('> '));
usb.ports[0].rx = '';
usb.write(0, 'toolbelt\r');
b.run(8000, () => usb.configured && usb.ports.length === 1 && /Toolbelt \d+\.\d+ on /.test(usb.ports[0].rx));
check(usb.ports.length === 1 && /Toolbelt \d+\.\d+ on /.test(usb.ports[0].rx), 'toolbelt: back to Toolbelt\'s menu, held open');
// Toolbelt 1.4 and later: what the bridge says it is, from its own .uf2
if (process.env.TB_ABOUT) {
  b.run(3000, () => usb.ports[0].rx.includes('USB to UART bridge'));
  check(usb.ports[0].rx.includes('USB to UART bridge: up to 4 serial ports'), 'Toolbelt\'s list: the bridge\'s description');
  usb.ports[0].rx = '';
  usb.write(0, 'about 1\r');
  b.run(3000, () => usb.ports[0].rx.includes('Pmod Type 3'));
  check(usb.ports[0].rx.includes('- First serial port (ACM0)') && usb.ports[0].rx.includes('Pmod Type 3'),
        'about 1: its feature lines');
}
console.log(fails ? `${fails} FAILED` : 'bridge under Toolbelt: all passed');
process.exit(fails ? 1 : 0);
