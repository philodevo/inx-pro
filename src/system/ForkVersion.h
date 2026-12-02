#pragma once

/**
 * @file ForkVersion.h
 * @brief Four-part firmware version for this fork's releases.
 *
 * Releases from this fork are tagged <upstream version>.<build>, e.g. 1.3.4.2.
 * The "Sync & Release" workflow writes the build number to the gitignored
 * ForkBuild.generated.h, so platformio.ini stays identical to upstream's (syncs
 * never conflict on the version line) and a new number only recompiles the few
 * files that include this header, not the whole firmware as a build flag would.
 * -DINX_FORK_BUILD=<n> still works for one-off builds. Local builds get build 0,
 * which sorts before any release of that version.
 */

#if !defined(INX_FORK_BUILD) && __has_include("ForkBuild.generated.h")
#include "ForkBuild.generated.h"
#endif
#ifndef INX_FORK_BUILD
#define INX_FORK_BUILD 0
#endif

#define INX_FORK_STR_(x) #x
#define INX_FORK_STR(x) INX_FORK_STR_(x)

/** Full version string, e.g. "1.3.4.2". */
#define INX_FULL_VERSION INX_VERSION "." INX_FORK_STR(INX_FORK_BUILD)
