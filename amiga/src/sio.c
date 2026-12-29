/* Serial port with a digital pad in port 1, and one in port 2 if the host says so. Buttons come from host_pad(). */
#include "hw.h"
static uint32_t ctrl, smode, baud = 0x88; static uint8_t rx; static int rxfull, phase, irqf; static uint32_t rx_at, ack_at; static int rx_w, ack_w; static uint32_t btn; uint32_t sio_polls;
void sio_events(uint32_t now)
{
    if (rx_w && (int32_t)(now - rx_at) >= 0) { rx_w = 0; rxfull = 1; }
    if (ack_w && (int32_t)(now - ack_at) >= 0) { ack_w = 0; if (ctrl & 0x1000) { irqf = 1; ps_istat |= 0x80; } }
}
int sio_next(uint32_t *w) { if (ack_w) { *w = ack_at; return 1; } return 0; }
void sio_data(uint32_t v)
{
    int ack = 0, p = ctrl >> 13 & 1; uint32_t t = 48, now = ps_time();      /* the real port takes baud * 8; nobody misses the wait */ uint8_t r = 0xFF;
    if ((ctrl & 3) == 3 && (!p || host_pads > 1)) switch (phase) {
        case 0: if ((v & 0xFF) == 1) { ack = 1; phase = 1; } else phase = 9; break;
        case 1: if ((v & 0xFF) == 0x42) { r = 0x41; ack = 1; phase = 2; btn = ~host_pad(p); sio_polls++; } else phase = 9; break;
        case 2: r = 0x5A; ack = 1; phase = 3; break;
        case 3: r = btn; ack = 1; phase = 4; break;
        case 4: r = btn >> 8; phase = 9; break;
    }
    rx = r; rxfull = 0; rx_w = 1; rx_at = now + t; if (ack) { ack_w = 1; ack_at = now + t + 48; }
}
uint32_t sio_r(uint32_t reg)
{
    uint32_t now = ps_time(); sio_events(now);
    if (reg == 0) { uint32_t v = rxfull ? rx : 0xFF; rxfull = 0; return v; }
    if (reg == 4) return 5 | rxfull << 1 | irqf << 9;
    return reg == 8 ? smode : reg == 0xA ? ctrl : baud;
}
void sio_w(uint32_t reg, uint32_t v)
{
    if (reg == 0) sio_data(v); else if (reg == 8) smode = v & 0xFFFF; else if (reg == 0xE) baud = v & 0xFFFF;
    else if (reg == 0xA) { if (v & 0x40) { ctrl = 0; phase = irqf = rxfull = rx_w = ack_w = 0; } else { if (v & 0x10) irqf = 0; if (!(v & 2) || ((v ^ ctrl) & 0x2000)) phase = 0; ctrl = v & 0xFFEF; } }
}
