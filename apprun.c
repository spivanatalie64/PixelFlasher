/*
 * apprun.c - native AppRun for the PixelFlasher Linux AppImage.
 *
 * Copyright (C) 2026 Natalie Cole-Clift Spiva
 * SPDX-License-Identifier: AGPL-3.0-or-later
 *
 * This program is free software: you can redistribute it and/or modify it under
 * the terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option) any
 * later version.
 *
 * Why this exists instead of a bash AppRun script:
 *  1. The old AppRun was a bash heredoc generated in CI. It put the AppDir's
 *     usr/lib on LD_LIBRARY_PATH even though the AppDir has no usr/lib (the
 *     PyInstaller bundle carries its own libs). That value did nothing useful
 *     and only left the child environment in a state PyInstaller then extended
 *     with its extraction dir.
 *  2. PixelFlasher shells out to /bin/sh for firmware extraction and the
 *     platform-tools check. When the PyInstaller bundle also shipped the build
 *     host's libreadline/libtinfo, children picked those up from the bundle
 *     path and bash died at startup on newer distros (e.g. Arch:
 *     "undefined symbol: rl_trim_arg_from_keyseq"). The bundle no longer ships
 *     those libs (see build-on-linux.spec), and this launcher points
 *     LD_LIBRARY_PATH at the system directories so nothing in the AppImage can
 *     shadow a distro library the shell needs.
 *  3. A compiled launcher does not need /bin/bash present to start the app,
 *     resolves its own directory without depending on how the runtime invokes
 *     AppRun (relative path, symlink, extracted dir), and has no shell quoting
 *     to get wrong when args are passed through.
 */

#define _GNU_SOURCE

#include <errno.h>
#include <libgen.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* System library directories. Always first on LD_LIBRARY_PATH so a bundled
 * copy of a lib the shell or base system needs cannot win the lookup. */
static const char *const SYSTEM_LIB_PATH =
    "/usr/lib:/usr/lib64:/usr/lib/x86_64-linux-gnu:/lib:/lib64";

int main(int argc, char **argv)
{
    char self[PATH_MAX];
    ssize_t len = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (len < 0) {
        fprintf(stderr, "PixelFlasher AppRun: readlink(/proc/self/exe): %s\n",
                strerror(errno));
        return 1;
    }
    self[len] = '\0';

    /* /proc/self/exe resolves symlinks, so the directory holding AppRun is the
     * AppDir root regardless of how the AppImage runtime started us. */
    char *appdir = dirname(self);

    /* Put the bundled usr/bin ahead of the inherited PATH, like the old script
     * did, so tools shipped beside PixelFlasher resolve first. */
    const char *old_path = getenv("PATH");
    if (old_path == NULL) {
        old_path = "";
    }
    size_t path_len = strlen(appdir) + strlen("/usr/bin:") + strlen(old_path) + 1;
    char *path = malloc(path_len);
    if (path == NULL) {
        fprintf(stderr, "PixelFlasher AppRun: out of memory\n");
        return 1;
    }
    snprintf(path, path_len, "%s/usr/bin:%s", appdir, old_path);
    if (setenv("PATH", path, 1) != 0) {
        fprintf(stderr, "PixelFlasher AppRun: setenv(PATH): %s\n", strerror(errno));
        free(path);
        return 1;
    }
    free(path);

    /* Overwrite, do not append: an inherited LD_LIBRARY_PATH from the caller's
     * environment is exactly what caused the shadowing in the first place. */
    if (setenv("LD_LIBRARY_PATH", SYSTEM_LIB_PATH, 1) != 0) {
        fprintf(stderr, "PixelFlasher AppRun: setenv(LD_LIBRARY_PATH): %s\n",
                strerror(errno));
        return 1;
    }

    char target[PATH_MAX];
    int written = snprintf(target, sizeof(target), "%s/usr/bin/PixelFlasher", appdir);
    if (written < 0 || (size_t)written >= sizeof(target)) {
        fprintf(stderr, "PixelFlasher AppRun: AppDir path too long\n");
        return 1;
    }

    /* execv wants argv[0] to be the target binary and the incoming arguments
     * untouched after it. */
    char **args = calloc((size_t)argc + 2, sizeof(char *));
    if (args == NULL) {
        fprintf(stderr, "PixelFlasher AppRun: out of memory\n");
        return 1;
    }
    args[0] = target;
    for (int i = 1; i < argc; i++) {
        args[i] = argv[i];
    }
    args[argc] = NULL;

    execv(target, args);

    /* Only reached if execv failed. */
    fprintf(stderr, "PixelFlasher AppRun: execv(%s): %s\n", target, strerror(errno));
    free(args);
    return 127;
}
