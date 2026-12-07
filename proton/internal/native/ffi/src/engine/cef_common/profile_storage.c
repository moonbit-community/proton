#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#elif !defined(_WIN32)
#define _XOPEN_SOURCE 700
#endif

#include "profile_storage.h"

#include "include/capi/cef_command_line_capi.h"
#include "include/capi/cef_preference_capi.h"
#include "include/capi/cef_request_context_capi.h"
#include "include/internal/cef_string.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char *proton_profile_userfree_to_utf8(cef_string_userfree_t value) {
  if (value == NULL) {
    return NULL;
  }
  char *copy = NULL;
  if (value->str != NULL && value->length > 0) {
    cef_string_utf8_t utf8 = {0};
    if (cef_string_to_utf8(value->str, value->length, &utf8) != 0 &&
        utf8.str != NULL && utf8.length > 0) {
      copy = (char *)malloc(utf8.length + 1);
      if (copy != NULL) {
        memcpy(copy, utf8.str, utf8.length);
        copy[utf8.length] = '\0';
      }
    }
    cef_string_utf8_clear(&utf8);
  }
  cef_string_userfree_free(value);
  return copy;
}

static int proton_profile_is_safe_dir_name(const char *name) {
  if (name == NULL || name[0] == '\0') {
    return 0;
  }
  if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
    return 0;
  }
  for (const char *p = name; *p != '\0'; p++) {
    if (*p == '/' || *p == '\\' || *p == ':') {
      return 0;
    }
  }
  return 1;
}

static char *proton_profile_global_cache_path(void) {
  cef_request_context_t *context = cef_request_context_get_global_context();
  if (context == NULL) {
    return NULL;
  }
  char *cache_path = NULL;
  if (context->get_cache_path != NULL) {
    cache_path =
        proton_profile_userfree_to_utf8(context->get_cache_path(context));
  }
  context->base.base.release((cef_base_ref_counted_t *)context);
  return cache_path;
}

/* Matches Chromium's ProfileManager::GetInitialProfileDir() when CEF's global
   request context uses cache_path == root_cache_path: --profile-directory
   switch, then Local State's profile.last_used, then "Default". */
static char *proton_profile_resolve_initial_profile_dir(void) {
  cef_command_line_t *command_line = cef_command_line_get_global();
  if (command_line != NULL) {
    char *switch_dir = NULL;
    if (command_line->get_switch_value != NULL) {
      cef_string_t switch_name = {0};
      const char *name = "profile-directory";
      cef_string_from_utf8(name, strlen(name), &switch_name);
      switch_dir = proton_profile_userfree_to_utf8(
          command_line->get_switch_value(command_line, &switch_name));
      cef_string_clear(&switch_name);
    }
    command_line->base.release((cef_base_ref_counted_t *)command_line);
    if (proton_profile_is_safe_dir_name(switch_dir)) {
      return switch_dir;
    }
    free(switch_dir);
  }

  cef_preference_manager_t *prefs = cef_preference_manager_get_global();
  if (prefs != NULL) {
    char *last_used = NULL;
    if (prefs->get_preference != NULL) {
      cef_string_t pref_name = {0};
      const char *name = "profile.last_used";
      cef_string_from_utf8(name, strlen(name), &pref_name);
      cef_value_t *value = prefs->get_preference(prefs, &pref_name);
      cef_string_clear(&pref_name);
      if (value != NULL) {
        if (value->get_type != NULL && value->get_type(value) == VTYPE_STRING &&
            value->get_string != NULL) {
          last_used = proton_profile_userfree_to_utf8(value->get_string(value));
        }
        value->base.release((cef_base_ref_counted_t *)value);
      }
    }
    prefs->base.release((cef_base_ref_counted_t *)prefs);
    if (proton_profile_is_safe_dir_name(last_used)) {
      return last_used;
    }
    free(last_used);
  }

  const char *fallback = "Default";
  char *copy = (char *)malloc(strlen(fallback) + 1);
  if (copy != NULL) {
    memcpy(copy, fallback, strlen(fallback) + 1);
  }
  return copy;
}

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

#define PROTON_PROFILE_PATH_CHARS 4096

static volatile LONG proton_profile_serial = 0;

static int proton_profile_utf8_to_wide(const char *value, wchar_t *out,
                                       size_t out_len) {
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value, -1, out,
                             (int)out_len) > 0;
}

static void proton_profile_remove_wide(const wchar_t *path) {
  DWORD attributes = GetFileAttributesW(path);
  if (attributes == INVALID_FILE_ATTRIBUTES) {
    return;
  }
  if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      RemoveDirectoryW(path);
    } else {
      DeleteFileW(path);
    }
    return;
  }
  if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
    DeleteFileW(path);
    return;
  }

  wchar_t pattern[PROTON_PROFILE_PATH_CHARS];
  if (_snwprintf_s(pattern, PROTON_PROFILE_PATH_CHARS, _TRUNCATE, L"%ls\\*",
                   path) < 0) {
    return;
  }
  WIN32_FIND_DATAW entry;
  HANDLE search = FindFirstFileW(pattern, &entry);
  if (search != INVALID_HANDLE_VALUE) {
    do {
      if (wcscmp(entry.cFileName, L".") == 0 ||
          wcscmp(entry.cFileName, L"..") == 0) {
        continue;
      }
      wchar_t child[PROTON_PROFILE_PATH_CHARS];
      if (_snwprintf_s(child, PROTON_PROFILE_PATH_CHARS, _TRUNCATE,
                       L"%ls\\%ls", path, entry.cFileName) >= 0) {
        proton_profile_remove_wide(child);
      }
    } while (FindNextFileW(search, &entry));
    FindClose(search);
  }
  RemoveDirectoryW(path);
}

int proton_profile_storage_create_temporary(char *path, size_t path_len,
                                            char *error, size_t error_len) {
  wchar_t base[PROTON_PROFILE_PATH_CHARS];
  DWORD base_len = GetTempPathW(PROTON_PROFILE_PATH_CHARS, base);
  if (base_len == 0 || base_len >= PROTON_PROFILE_PATH_CHARS) {
    snprintf(error, error_len, "failed to resolve temporary directory: %lu",
             (unsigned long)GetLastError());
    return 0;
  }
  for (int attempt = 0; attempt < 128; attempt++) {
    wchar_t candidate[PROTON_PROFILE_PATH_CHARS];
    LONG serial = InterlockedIncrement(&proton_profile_serial);
    if (_snwprintf_s(candidate, PROTON_PROFILE_PATH_CHARS, _TRUNCATE,
                     L"%lsproton-cef-%lu-%llu-%ld", base,
                     (unsigned long)GetCurrentProcessId(),
                     (unsigned long long)GetTickCount64(), (long)serial) < 0) {
      break;
    }
    if (!CreateDirectoryW(candidate, NULL)) {
      if (GetLastError() == ERROR_ALREADY_EXISTS) {
        continue;
      }
      break;
    }
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, candidate, -1, path,
                            (int)path_len, NULL, NULL) > 0) {
      return 1;
    }
    proton_profile_remove_wide(candidate);
    break;
  }
  snprintf(error, error_len, "failed to create temporary browser storage: %lu",
           (unsigned long)GetLastError());
  return 0;
}

void proton_profile_storage_remove_temporary(const char *path) {
  wchar_t wide_path[PROTON_PROFILE_PATH_CHARS];
  if (path != NULL && path[0] != '\0' &&
      proton_profile_utf8_to_wide(path, wide_path, PROTON_PROFILE_PATH_CHARS)) {
    proton_profile_remove_wide(wide_path);
  }
}

static int proton_profile_normalize_wide(const char *utf8_path, wchar_t *out,
                                         size_t out_len) {
  wchar_t raw[PROTON_PROFILE_PATH_CHARS];
  if (!proton_profile_utf8_to_wide(utf8_path, raw, PROTON_PROFILE_PATH_CHARS)) {
    return 0;
  }
  DWORD len = GetFullPathNameW(raw, (DWORD)out_len, out, NULL);
  if (len == 0 || len >= out_len) {
    return 0;
  }
  while (len > 0 && (out[len - 1] == L'\\' || out[len - 1] == L'/')) {
    if (len == 3 && out[1] == L':' && out[2] == L'\\') {
      break;
    }
    out[--len] = L'\0';
  }
  return len > 0;
}

void proton_profile_storage_clear_browser_sessions(const char *root_cache_dir) {
  if (root_cache_dir == NULL || root_cache_dir[0] == '\0') {
    return;
  }
  char *cache_path = proton_profile_global_cache_path();
  if (cache_path == NULL || cache_path[0] == '\0') {
    free(cache_path);
    return;
  }

  wchar_t norm_root[PROTON_PROFILE_PATH_CHARS];
  wchar_t norm_cache[PROTON_PROFILE_PATH_CHARS];
  if (!proton_profile_normalize_wide(root_cache_dir, norm_root,
                                     PROTON_PROFILE_PATH_CHARS) ||
      !proton_profile_normalize_wide(cache_path, norm_cache,
                                     PROTON_PROFILE_PATH_CHARS)) {
    free(cache_path);
    return;
  }
  free(cache_path);

  size_t root_len = wcslen(norm_root);
  size_t cache_len = wcslen(norm_cache);
  int same_as_root = (_wcsicmp(norm_root, norm_cache) == 0);
  int within_root =
      same_as_root ||
      (cache_len > root_len &&
       _wcsnicmp(norm_root, norm_cache, root_len) == 0 &&
       (norm_root[root_len - 1] == L'\\' || norm_cache[root_len] == L'\\'));
  if (!within_root) {
    return;
  }

  wchar_t sessions_path[PROTON_PROFILE_PATH_CHARS];
  const wchar_t *sep =
      (cache_len > 0 && norm_cache[cache_len - 1] == L'\\') ? L"" : L"\\";
  if (same_as_root) {
    char *profile_dir = proton_profile_resolve_initial_profile_dir();
    if (profile_dir == NULL) {
      return;
    }
    wchar_t wide_profile_dir[PROTON_PROFILE_PATH_CHARS];
    int ok = proton_profile_utf8_to_wide(profile_dir, wide_profile_dir,
                                         PROTON_PROFILE_PATH_CHARS);
    free(profile_dir);
    if (!ok) {
      return;
    }
    if (_snwprintf_s(sessions_path, PROTON_PROFILE_PATH_CHARS, _TRUNCATE,
                     L"%ls%ls%ls\\Sessions", norm_cache, sep,
                     wide_profile_dir) >= 0) {
      proton_profile_remove_wide(sessions_path);
    }
  } else {
    if (_snwprintf_s(sessions_path, PROTON_PROFILE_PATH_CHARS, _TRUNCATE,
                     L"%ls%lsSessions", norm_cache, sep) >= 0) {
      proton_profile_remove_wide(sessions_path);
    }
  }
}

#else

#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

#define PROTON_PROFILE_PATH_BYTES 4096

static void proton_profile_remove_path(const char *path) {
  struct stat info;
  if (lstat(path, &info) != 0) {
    return;
  }
  if (!S_ISDIR(info.st_mode) || S_ISLNK(info.st_mode)) {
    (void)unlink(path);
    return;
  }

  DIR *directory = opendir(path);
  if (directory != NULL) {
    struct dirent *entry;
    while ((entry = readdir(directory)) != NULL) {
      if (strcmp(entry->d_name, ".") == 0 ||
          strcmp(entry->d_name, "..") == 0) {
        continue;
      }
      char child[PROTON_PROFILE_PATH_BYTES];
      int written = snprintf(child, sizeof(child), "%s/%s", path,
                             entry->d_name);
      if (written > 0 && (size_t)written < sizeof(child)) {
        proton_profile_remove_path(child);
      }
    }
    closedir(directory);
  }
  (void)rmdir(path);
}

int proton_profile_storage_create_temporary(char *path, size_t path_len,
                                            char *error, size_t error_len) {
  const char *base = getenv("TMPDIR");
  if (base == NULL || base[0] == '\0') {
    base = "/tmp";
  }
  int written = snprintf(path, path_len, "%s%sproton-cef-XXXXXX", base,
                         base[strlen(base) - 1] == '/' ? "" : "/");
  if (written < 0 || (size_t)written >= path_len) {
    snprintf(error, error_len, "temporary browser storage path is too long");
    return 0;
  }
  if (mkdtemp(path) == NULL) {
    snprintf(error, error_len, "failed to create temporary browser storage: %s",
             strerror(errno));
    path[0] = '\0';
    return 0;
  }
  return 1;
}

void proton_profile_storage_remove_temporary(const char *path) {
  if (path != NULL && path[0] != '\0') {
    proton_profile_remove_path(path);
  }
}

static int proton_profile_normalize_posix(const char *path, char *out,
                                          size_t out_len) {
  if (path == NULL || path[0] == '\0') {
    return 0;
  }
  char *resolved = realpath(path, NULL);
  const char *source = resolved != NULL ? resolved : path;
  size_t len = strlen(source);
  while (len > 1 && source[len - 1] == '/') {
    len--;
  }
  if (len == 0 || len >= out_len) {
    free(resolved);
    return 0;
  }
  memcpy(out, source, len);
  out[len] = '\0';
  free(resolved);
  return 1;
}

void proton_profile_storage_clear_browser_sessions(const char *root_cache_dir) {
  if (root_cache_dir == NULL || root_cache_dir[0] == '\0') {
    return;
  }
  char *cache_path = proton_profile_global_cache_path();
  if (cache_path == NULL || cache_path[0] == '\0') {
    free(cache_path);
    return;
  }

  char norm_root[PROTON_PROFILE_PATH_BYTES];
  char norm_cache[PROTON_PROFILE_PATH_BYTES];
  if (!proton_profile_normalize_posix(root_cache_dir, norm_root,
                                      sizeof(norm_root)) ||
      !proton_profile_normalize_posix(cache_path, norm_cache,
                                      sizeof(norm_cache))) {
    free(cache_path);
    return;
  }
  free(cache_path);

  size_t root_len = strlen(norm_root);
  size_t cache_len = strlen(norm_cache);
  int same_as_root = (strcmp(norm_root, norm_cache) == 0);
  int within_root =
      same_as_root ||
      (cache_len > root_len && strncmp(norm_root, norm_cache, root_len) == 0 &&
       (norm_root[root_len - 1] == '/' || norm_cache[root_len] == '/'));
  if (!within_root) {
    return;
  }

  char sessions_path[PROTON_PROFILE_PATH_BYTES];
  const char *sep =
      (cache_len > 0 && norm_cache[cache_len - 1] == '/') ? "" : "/";
  if (same_as_root) {
    char *profile_dir = proton_profile_resolve_initial_profile_dir();
    if (profile_dir == NULL) {
      return;
    }
    int written = snprintf(sessions_path, sizeof(sessions_path),
                           "%s%s%s/Sessions", norm_cache, sep, profile_dir);
    free(profile_dir);
    if (written > 0 && (size_t)written < sizeof(sessions_path)) {
      proton_profile_remove_path(sessions_path);
    }
  } else {
    int written = snprintf(sessions_path, sizeof(sessions_path), "%s%sSessions",
                           norm_cache, sep);
    if (written > 0 && (size_t)written < sizeof(sessions_path)) {
      proton_profile_remove_path(sessions_path);
    }
  }
}

#endif
