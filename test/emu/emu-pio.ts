// Toolbench's emulator tests: PIO on the simulated clock. rp2040js runs PIO
// from a timer of its own, as fast as it can and without the clock
// dividers: here each state machine runs at clk_sys / its divider instead,
// so a UART's or a logic analyzer's timing is as on the chip.
//
// rp2040js counts time at 125 MHz whatever the firmware sets clk_sys to:
// a cycle here is 8 ns. `before(ns)`, if given, runs at each step of the
// clock first, with the time in ns: a test drives input pins from it.
export function pioOnTheClock(b: any, before?: (ns: number) => void) {
  const mcu: any = b.sim.rp2040, clock: any = b.sim.clock;
  const acc = [new Float64Array(4), new Float64Array(4)];
  for (const pio of mcu.pio) { pio.run = () => {}; pio.stopped = true; }
  const tick = clock.tick.bind(clock);
  clock.tick = (ns: number) => {
    tick(ns);
    if (before) before(clock.nanos);
    const cycles = ns / 8;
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
