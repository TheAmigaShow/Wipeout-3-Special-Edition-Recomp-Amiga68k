#ifndef CARD_H
#define CARD_H
#include "lean.h"
uint32_t card_bios(CPUState *cpu, uint32_t f, uint32_t a, uint32_t b, uint32_t c);      /* f = 0xA00 or 0xB00 + the BIOS call's number */
void bios_deliver(CPUState *cpu, uint32_t cls, uint32_t spec); extern uint32_t card_saves; extern int card_none, card_failed;
#endif
