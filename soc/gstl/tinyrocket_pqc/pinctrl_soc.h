/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * The SiFive UART driver includes <zephyr/drivers/pinctrl.h>, which needs this
 * header from every SoC. This SoC has no pin multiplexer (CONFIG_PINCTRL is
 * off); the header only provides the pin type that pinctrl.h refers to.
 */
#ifndef ROCKET_PQC_SOC_TINYROCKET_PQC_PINCTRL_SOC_H_
#define ROCKET_PQC_SOC_TINYROCKET_PQC_PINCTRL_SOC_H_

#include <stdint.h>

typedef uint32_t pinctrl_soc_pin_t;

#endif
