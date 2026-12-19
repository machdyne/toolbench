/*
 * Toolbench bridge: USB to UARTs (docs/bridge.md).
 *
 * ACM0 is the console (the menu); ACM1 to ACM4 are UART ports 1 to 4. Each
 * port runs on one of the RP2040's two hardware UARTs when its pins allow,
 * or on a UART made in PIO on any pins. This file is the part with no
 * hardware in it (the settings, the checks, which engine runs a port, PIO
 * frames), so the host tests use it as it is.
 */

#ifndef BRIDGE_H
#define BRIDGE_H

#include <stdint.h>
#include <stddef.h>

#define BR_PORTS 4
#define BR_NONE (-1)            /* no pin */
#define BR_MAGIC 0x31524254u    /* "TBR1" */
#define BR_VERSION 1
#define BR_BAUD_MIN 300
#define BR_BAUD_MAX 3000000

enum { BR_PAR_NONE, BR_PAR_ODD, BR_PAR_EVEN };
enum { BR_FLOW_NONE, BR_FLOW_RTSCTS };

struct br_port {
	uint8_t on;
	int8_t tx, rx;          /* data: the board sends on tx, receives on rx */
	int8_t rts, cts;        /* flow control: rts out (low: send to me), cts in */
	int8_t dtr;             /* the computer's DTR on a pin (low: asserted), or BR_NONE */
	uint8_t bits;           /* 5 to 8 */
	uint8_t parity;         /* BR_PAR_ */
	uint8_t stop;           /* 1 or 2 */
	uint8_t flow;           /* BR_FLOW_ */
	uint8_t follow;         /* the computer's settings (baud, format) apply */
	uint8_t pad;
	uint32_t baud;
};

struct br_cfg {
	uint32_t magic;
	uint16_t version, size;
	struct br_port port[BR_PORTS];
	uint8_t ui, theme;      /* the menu's look (tbui) */
	uint8_t pad[2];
};

/* what runs a port */
enum { BR_ENG_OFF, BR_ENG_UART0, BR_ENG_UART1, BR_ENG_PIO };
struct br_plan {
	int engine;             /* BR_ENG_ */
	int pio, sm_tx, sm_rx;  /* BR_ENG_PIO: the PIO block and its state machines (-1: none) */
	int hw_flow;            /* hardware UART: its own CTS/RTS pins (else in software) */
	const char *why;        /* BR_ENG_OFF on a port that is on: why */
};

/* the board: name, pins that are not free, names for pins, defaults */
struct br_board {
	const char *name;
	uint32_t reserved;      /* a bit per GPIO the board uses itself */
	const char *const *labels;      /* per GPIO, or NULL: "PMOD 2", "IO 1" */
	struct br_port defaults[BR_PORTS];
};
extern const struct br_board br_board;

void br_defaults(struct br_cfg *c, const struct br_board *b);
/* a whole, current struct: else 0 (and the caller takes the defaults) */
int br_valid(const struct br_cfg *c);
/* a port that is on and cannot run as set: why (else NULL) */
const char *br_check(const struct br_cfg *c, const struct br_board *b, int i);
/* which engine runs each port (the hardware UARTs first, in port order) */
void br_plan(const struct br_cfg *c, const struct br_board *b, struct br_plan plan[BR_PORTS]);

/* the hardware UARTs' pins: can gpio be uart u's tx (rx, cts, rts)? */
int br_hw_pin(int u, int gpio, char what);

/* "8N1" */
void br_format(const struct br_port *p, char *s, size_t n);
int br_parse_format(const char *s, struct br_port *p);
/* "GPIO17 (PMOD 2)", "-" */
void br_pin_name(const struct br_board *b, int gpio, char *s, size_t n);

/* PIO frames: the transmitter takes (bits - 1) | frame << 5, the frame LSB
 * first: start bit, data, parity, stop bits; the receiver gives the data
 * and parity bits in the top of a word, or all ones for a bad stop bit */
int br_frame_bits(const struct br_port *p);             /* bits per frame */
uint32_t br_frame_tx(const struct br_port *p, uint8_t data);
int br_frame_rx_bits(const struct br_port *p);          /* data + parity */
/* the byte (0-255), or -1 framing error, -2 parity error */
int br_frame_rx(const struct br_port *p, uint32_t word);

/* the commands the console takes, for scripts and the full screen alike:
 * returns 0 done, 1 done and port i changed (*changed = i, -1 all), -1 an
 * error (in err) */
int br_command_port(struct br_cfg *c, const struct br_board *b, char *args, int *changed,
                    char *err, size_t n);

#endif
