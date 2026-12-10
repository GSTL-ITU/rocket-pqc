/*
 * SPDX-License-Identifier: Apache-2.0
 *
 * An empty libudev.so.1 for Vivado in a container. After route_design and
 * write_bitstream, Vivado's license library (libXil_lmgr11.so, through WebTalk
 * host info) dlopen()s libudev.so.1 and enumerates devices; with Ubuntu
 * 24.04's libudev in our container that crashes in realloc() (SIGSEGV or
 * SIGABRT), after the work is done but before the checkpoint/bitstream is
 * written. This stub, found first on LD_LIBRARY_PATH, provides the functions
 * the library looks up (strings libXil_lmgr11.so | grep ^udev_) and reports
 * no devices. Nothing else in the FPGA flow uses libudev.
 */
#include <stddef.h>

static char dummy;

void *udev_new(void) { return &dummy; }
void *udev_unref(void *u) { (void)u; return NULL; }

void *udev_enumerate_new(void *u) { (void)u; return &dummy; }
void *udev_enumerate_unref(void *e) { (void)e; return NULL; }
int udev_enumerate_scan_devices(void *e) { (void)e; return 0; }
void *udev_enumerate_get_list_entry(void *e) { (void)e; return NULL; }

void *udev_list_entry_get_next(void *l) { (void)l; return NULL; }
const char *udev_list_entry_get_name(void *l) { (void)l; return NULL; }
const char *udev_list_entry_get_value(void *l) { (void)l; return NULL; }

void *udev_device_new_from_syspath(void *u, const char *p) { (void)u; (void)p; return NULL; }
void *udev_device_unref(void *d) { (void)d; return NULL; }
const char *udev_device_get_devnode(void *d) { (void)d; return NULL; }
const char *udev_device_get_devpath(void *d) { (void)d; return NULL; }
const char *udev_device_get_devtype(void *d) { (void)d; return NULL; }
const char *udev_device_get_subsystem(void *d) { (void)d; return NULL; }
const char *udev_device_get_sysname(void *d) { (void)d; return NULL; }
const char *udev_device_get_sysnum(void *d) { (void)d; return NULL; }
const char *udev_device_get_syspath(void *d) { (void)d; return NULL; }
void *udev_device_get_devlinks_list_entry(void *d) { (void)d; return NULL; }
void *udev_device_get_properties_list_entry(void *d) { (void)d; return NULL; }
