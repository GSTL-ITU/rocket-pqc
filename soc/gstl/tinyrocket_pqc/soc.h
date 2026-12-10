/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * The SiFive UART driver divides this clock by the baud rate.
 */
#ifndef ROCKET_PQC_SOC_TINYROCKET_PQC_SOC_H_
#define ROCKET_PQC_SOC_TINYROCKET_PQC_SOC_H_

#include <zephyr/devicetree.h>

#define SIFIVE_PERIPHERAL_CLOCK_FREQUENCY DT_PROP(DT_NODELABEL(pbus_clk), clock_frequency)

#endif
