#ifndef PROTON_ENGINE_CEF_COMMON_PROFILE_STORAGE_H
#define PROTON_ENGINE_CEF_COMMON_PROFILE_STORAGE_H

#include <stddef.h>
#include <stdint.h>

/* CEF 120+ locks root_cache_path per process. Runtimes without an explicit
   persistent profile use this unique temporary root for their full lifetime. */
int proton_profile_storage_create_temporary(char *path, size_t path_len,
                                            char *error, size_t error_len);
void proton_profile_storage_remove_temporary(const char *path);

/* Clears `<profile_dir>/Sessions` only after verifying that the fully resolved
   `profile_dir` (resolving Windows junctions/symlinks and POSIX symlinks) is a
   strict descendant directory of the fully resolved `root_cache_dir`. Returns
   1 on success (including when `Sessions` is absent or `profile_dir` is not a
   strict child of `root_cache_dir`), or 0 and writes the failing path and OS
   error into `warning` when removing an existing restore record fails. */
int proton_profile_storage_clear_sessions_in_profile(const char *root_cache_dir,
                                                     const char *profile_dir,
                                                     char *warning,
                                                     size_t warning_len);

/* Clears Chromium's Chrome-style browser session restore logs (`Sessions`)
   for the active global CEF request context after CEF acquires the profile
   lock and before any browser is created, using
   `cef_request_context_get_global_context()->get_cache_path()` as the source
   of truth. Records any deletion failure for the runtime startup log. */
void proton_profile_storage_clear_browser_sessions(const char *root_cache_dir);

void proton_profile_storage_clear_warning(void);
int32_t proton_profile_storage_last_warning(char *buffer, int32_t buffer_len);

#endif
