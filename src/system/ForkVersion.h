#pragma once

/**
 * @file ForkVersion.h
 * @brief Four-part firmware version for this fork's releases.
 *
 * Releases from this fork are tagged <upstream version>.<build>, e.g. 1.3.4.2.
 * The "Sync & Release" workflow passes the build number in at compile time
 * (PLATFORMIO_BUILD_FLAGS=-DINX_FORK_BUILD=<n>), so platformio.ini stays
 * identical to upstream's and syncs never conflict on the version line.
 * Local builds get build 0, which sorts before any release of that version.
 */

#ifndef INX_FORK_BUILD
#define INX_FORK_BUILD 0
#endif

#define INX_FORK_STR_(x) #x
#define INX_FORK_STR(x) INX_FORK_STR_(x)

/** Full version string, e.g. "1.3.4.2". */
#define INX_FULL_VERSION INX_VERSION "." INX_FORK_STR(INX_FORK_BUILD)
