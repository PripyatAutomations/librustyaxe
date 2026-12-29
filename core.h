//      This is part of rustyrig-fw.
// https://github.com/pripyatautomations/rustyrig-fw
//
// Do not pay money for this, except donations to the project, if you wish to.
// The software is not for sale. It is freely available, always.
//
// SPDX-License-Identifier: MIT
#if !defined(__librustyaxe_core_h)
#define __librustyaxe_core_h
#include <stdbool.h>
#include <stdint.h>
#include <errno.h>
#if defined(__APPLE__)
/* Darwin supplies strlcpy/strlcat in the system C library. */
#include <string.h>
#else
#include <bsd/string.h>
#endif
#ifndef _WIN32
#include <sys/resource.h>
#endif
/* RustyAxe's SDK features must not come from an application's build_config.h. */
#include <librustyaxe/build_config.h>
#include <librustyaxe/subproc.h>
#include <librustyaxe/acl.h>
#include <librustyaxe/config.h>
#include <librustyaxe/daemon.h>
#include <librustyaxe/dict.h>
#include <librustyaxe/struct.h>
#include <librustyaxe/event-bus.h>
#include <librustyaxe/eeprom.h>
#include <librustyaxe/io.h>
#include <librustyaxe/io.serial.h>
#include <librustyaxe/io.socket.h>
#include <librustyaxe/irc.format.h>
#include <librustyaxe/json.h>
#include <librustyaxe/geojson.h>
#include <librustyaxe/list.h>
#include <librustyaxe/logger.h>
#include <librustyaxe/maidenhead.h>
#include <librustyaxe/module.h>
#include <librustyaxe/http.client.h>
#include <librustyaxe/posix.h>
#include <librustyaxe/ringbuffer.h>
#include <librustyaxe/util.file.h>
#include <librustyaxe/util.math.h>
#include <librustyaxe/util.string.h>
#include <librustyaxe/util.mem.h>
#include <librustyaxe/util.time.h>

static inline bool toggle(bool *v) {
   *v = !v;

   return *v;
}

#endif // !defined(__librustyaxe_core_h)
