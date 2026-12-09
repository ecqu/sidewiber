#ifndef STUB_HW_UART_H
#define STUB_HW_UART_H
#include <stdint.h>
/* Host stub of just enough of the Pico UART API for ffb_transport.c. */
typedef struct { volatile uint32_t dr; volatile uint32_t fr; } uart_hw_t;
typedef struct stub_uart_inst stub_uart_inst_t;
extern stub_uart_inst_t *const uart0;
uart_hw_t *uart_get_hw(stub_uart_inst_t *u);
#endif
