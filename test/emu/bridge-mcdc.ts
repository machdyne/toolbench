// Toolbench's emulator tests: a USB host for every CDC ACM interface of a
// device in rp2040js (its own USBCDC opens one): enumeration, line coding,
// DTR/RTS, data both ways on each port. A vendor interface (class 0xFF,
// as CMSIS-DAP v2's) is a port too: its IN transfers are kept one by one
// in `packets`, since there a packet is a message.
import { createSetupPacket, getDescriptorPacket, setDeviceAddressPacket, setDeviceConfigurationPacket } from '../src/usb/setup.js';
import { DataDirection, DescriptorType, SetupRecipient, SetupType } from '../src/usb/interfaces.js';

type Port = { in: number; out: number; tx: number[]; pending: number | null; rx: string; vendor: boolean; packets: Buffer[] };

export class MultiCDC {
  ports: Port[] = [];
  configured = false;
  private descSize: number | null = null;
  private desc: number[] = [];
  private queue: { setup: Uint8Array; data?: Uint8Array }[] = [];
  private busy = false;
  private ep0data: Uint8Array | null = null;

  constructor(readonly usb: any) {
    usb.onUSBEnabled = () => usb.resetDevice();
    usb.onResetReceived = () => usb.sendSetupPacket(setDeviceAddressPacket(1));
    usb.onEndpointWrite = (ep: number, buf: Uint8Array) => {
      if (ep === 0) {
        if (buf.length === 0) { this.ack(); return; }
        if (this.descSize == null && buf.length === 9 && buf[1] === DescriptorType.Configration) {
          this.descSize = buf[2] | (buf[3] << 8);
          usb.sendSetupPacket(getDescriptorPacket(DescriptorType.Configration, this.descSize));
        } else if (this.descSize != null && this.desc.length < this.descSize) {
          this.desc.push(...buf);
          if (this.desc.length === this.descSize) {
            this.parse();
            this.busy = true;
            usb.sendSetupPacket(setDeviceConfigurationPacket(1));
          }
        }
        return;
      }
      const p = this.ports.find((q) => q.in === ep);
      if (p) { p.rx += Buffer.from(buf).toString('latin1'); if (p.vendor) p.packets.push(Buffer.from(buf)); }
    };
    usb.onEndpointRead = (ep: number, size: number) => {
      if (ep === 0) {
        // the data stage of a request with data (SET_LINE_CODING); a
        // status stage (after IN data) is left to the next setup packet
        if (this.ep0data) { const d = this.ep0data; this.ep0data = null; usb.endpointReadDone(0, d); }
        return;
      }
      const p = this.ports.find((q) => q.out === ep);
      if (!p) return;
      if (!p.tx.length) { p.pending = size; return; }
      this.complete(p, size);
    };
  }

  private parse() {
    let i = 0, data = false;
    let cur: Port | null = null;
    while (i < this.desc.length) {
      const len = this.desc[i], type = this.desc[i + 1];
      if (type === DescriptorType.Interface) {
        const cls = this.desc[i + 5];
        data = cls === 10 || cls === 0xff;  // CDC data, or a vendor interface
        if (data) { cur = { in: -1, out: -1, tx: [], pending: null, rx: '', vendor: cls === 0xff, packets: [] }; this.ports.push(cur); }
      }
      if (data && cur && type === DescriptorType.Endpoint && (this.desc[i + 3] & 3) === 2) {
        const a = this.desc[i + 2];
        if (a & 0x80) cur.in = a & 0xf; else cur.out = a & 0xf;
      }
      i += len;
    }
  }

  private ack() {
    if (this.descSize == null) {
      this.usb.sendSetupPacket(getDescriptorPacket(DescriptorType.Configration, 9));
      return;
    }
    if (!this.configured && this.busy) {
      this.configured = true;
      // every port opened, as a terminal program does: 115200 8N1, DTR and RTS
      for (let k = 0; k < this.ports.length; k++) if (!this.ports[k].vendor) { this.lineCoding(k, 115200, 8, 0, 1); this.lines(k, true, true); }
    }
    this.busy = false;
    this.next();
  }

  private next() {
    if (this.busy || !this.queue.length) return;
    const r = this.queue.shift()!;
    this.busy = true;
    this.ep0data = r.data ?? null;
    this.usb.sendSetupPacket(r.setup);
  }

  lineCoding(port: number, baud: number, bits: number, parity: number, stop: number) {
    const d = new Uint8Array(7);
    new DataView(d.buffer).setUint32(0, baud, true);
    d[4] = stop === 2 ? 2 : 0; d[5] = parity; d[6] = bits;
    this.queue.push({ setup: createSetupPacket({ dataDirection: DataDirection.HostToDevice, type: SetupType.Class,
      recipient: SetupRecipient.Interface, bRequest: 0x20, wValue: 0, wIndex: 2 * port, wLength: 7 }), data: d });
    this.next();
  }

  lines(port: number, dtr: boolean, rts: boolean) {
    this.queue.push({ setup: createSetupPacket({ dataDirection: DataDirection.HostToDevice, type: SetupType.Class,
      recipient: SetupRecipient.Interface, bRequest: 0x22, wValue: (dtr ? 1 : 0) | (rts ? 2 : 0), wIndex: 2 * port, wLength: 0 }) });
    this.next();
  }

  get idle() { return !this.busy && !this.queue.length; }

  private complete(p: Port, size: number) {
    const b = new Uint8Array(Math.min(size, p.tx.length));
    for (let i = 0; i < b.length; i++) b[i] = p.tx.shift()!;
    this.usb.endpointReadDone(p.out, b);
  }

  // one packet to a vendor port (as one OUT transfer)
  packet(port: number, b: number[]) {
    const p = this.ports[port];
    p.tx.push(...b);
    if (p.pending != null) { const n = p.pending; p.pending = null; this.complete(p, n); }
  }

  write(port: number, s: string) {
    const p = this.ports[port];
    for (const c of s) p.tx.push(c.charCodeAt(0));
    if (p.pending != null) { const n = p.pending; p.pending = null; this.complete(p, n); }
  }
}

