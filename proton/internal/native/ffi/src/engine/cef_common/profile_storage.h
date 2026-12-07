#ifndef PROTON_ENGINE_CEF_COMMON_PROFILE_STORAGE_H
#define PROTON_ENGINE_CEF_COMMON_PROFILE_STORAGE_H

#include <stddef.h>

/* CEF 120+ locks root_cache_path per process. Runtimes without an explicit
   persistent profile use this unique temporary root for their full lifetime. */
int proton_profile_storage_create_temporary(char *path, size_t path_len,
                                            char *error, size_t error_len);
void proton_profile_storage_remove_temporary(const char *path);
/* Clears Chromium's Chrome-style browser session restore logs (`Sessions`)
   for the active global CEF request context after CEF acquires the profile
   lock and before any browser is created, so unclean exits never spawn
   unmanaged Chromium windows trying to restore `https://proton.localhost/...`.
   Resolves the target directory from `cef_request_context_get_global_context()`
   (and Chromium's initial profile directory when that cache path equals
   `root_cache_dir`), leaving cookies, storage, and any other profiles intact. */
void proton_profile_storage_clear_browser_sessions(const char *root_cache_dir);

#endif
