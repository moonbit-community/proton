#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#elif !defined(_WIN32)
#define _XOPEN_SOURCE 700
#endif

#include "profile_storage.h"

#include "include/capi/cef_request_context_capi.h"
#include "include/internal/cef_string.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROTON_PROFILE_WARNING_BYTES 1024

static char g_proton_profile_startup_warning[PROTON_PROFILE_WARNING_BYTES];

void proton_profile_storage_clear_warning(void) {
  g_proton_profile_startup_warning[0] = '\0';
}

static void proton_profile_storage_set_warning(const char *message) {
  if (message == NULL || message[0] == '\0') {
    g_proton_profile_startup_warning[0] = '\0';
    return;
  }
  snprintf(g_proton_profile_startup_warning,
           sizeof(g_proton_profile_startup_warning), "%s", message);
}

int32_t proton_profile_storage_last_warning(char *buffer, int32_t buffer_len) {
  int32_t required = (int32_t)strlen(g_proton_profile_startup_warning);
  if (buffer == NULL || buffer_len <= 0) {
    return required;
  }
  if (buffer_len == 1) {
    buffer[0] = '\0';
    return required;
  }
  int32_t copy_len = required;
  if (copy_len > buffer_len - 1) {
    copy_len = buffer_len - 1;
  }
  memcpy(buffer, g_proton_profile_startup_warning, (size_t)copy_len);
  buffer[copy_len] = '\0';
  return required;
}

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

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>

#define PROTON_PROFILE_PATH_CHARS 4096

static volatile LONG proton_profile_serial = 0;

typedef struct {
  int failed;
  DWORD error_code;
  char path[PROTON_PROFILE_WARNING_BYTES];
} proton_profile_remove_failure_t;

static int proton_profile_utf8_to_wide(const char *value, wchar_t *out,
                                       size_t out_len) {
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value, -1, out,
                             (int)out_len) > 0;
}

static void proton_profile_wide_to_utf8_display(const wchar_t *wide_path,
                                                char *out, size_t out_len) {
  if (out == NULL || out_len == 0) {
    return;
  }
  const wchar_t *display = wide_path;
  if (wcsncmp(display, L"\\\\?\\UNC\\", 8) == 0) {
    /* Format `\\?\UNC\server\share` as `\\server\share`. */
    wchar_t unc[PROTON_PROFILE_PATH_CHARS];
    if (_snwprintf_s(unc, PROTON_PROFILE_PATH_CHARS, _TRUNCATE, L"\\\\%ls",
                     display + 8) >= 0) {
      if (WideCharToMultiByte(CP_UTF8, 0, unc, -1, out, (int)out_len, NULL,
                              NULL) > 0) {
        return;
      }
    }
  } else if (wcsncmp(display, L"\\\\?\\", 4) == 0) {
    display += 4;
  }
  if (WideCharToMultiByte(CP_UTF8, 0, display, -1, out, (int)out_len, NULL,
                          NULL) <= 0) {
    snprintf(out, out_len, "<unprintable path>");
  }
}

static void proton_profile_record_win_failure(
    proton_profile_remove_failure_t *failure, const wchar_t *path,
    DWORD error_code) {
  if (failure == NULL || failure->failed) {
    return;
  }
  if (error_code == ERROR_FILE_NOT_FOUND ||
      error_code == ERROR_PATH_NOT_FOUND) {
    return;
  }
  failure->failed = 1;
  failure->error_code = error_code;
  proton_profile_wide_to_utf8_display(path, failure->path,
                                      sizeof(failure->path));
}

static void proton_profile_remove_wide(
    const wchar_t *path, proton_profile_remove_failure_t *failure) {
  DWORD attributes = GetFileAttributesW(path);
  if (attributes == INVALID_FILE_ATTRIBUTES) {
    proton_profile_record_win_failure(failure, path, GetLastError());
    return;
  }
  if ((attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    if ((attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      if (!RemoveDirectoryW(path)) {
        proton_profile_record_win_failure(failure, path, GetLastError());
      }
    } else {
      if (!DeleteFileW(path)) {
        proton_profile_record_win_failure(failure, path, GetLastError());
      }
    }
    return;
  }
  if ((attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
    if (!DeleteFileW(path)) {
      proton_profile_record_win_failure(failure, path, GetLastError());
    }
    return;
  }

  wchar_t pattern[PROTON_PROFILE_PATH_CHARS];
  if (_snwprintf_s(pattern, PROTON_PROFILE_PATH_CHARS, _TRUNCATE, L"%ls\\*",
                   path) < 0) {
    proton_profile_record_win_failure(failure, path, ERROR_FILENAME_EXCED_RANGE);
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
        proton_profile_remove_wide(child, failure);
      } else {
        proton_profile_record_win_failure(failure, path,
                                          ERROR_FILENAME_EXCED_RANGE);
      }
    } while (FindNextFileW(search, &entry));
    DWORD find_err = GetLastError();
    if (find_err != ERROR_NO_MORE_FILES) {
      proton_profile_record_win_failure(failure, path, find_err);
    }
    FindClose(search);
  } else {
    proton_profile_record_win_failure(failure, path, GetLastError());
  }
  if (!RemoveDirectoryW(path)) {
    proton_profile_record_win_failure(failure, path, GetLastError());
  }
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
    proton_profile_remove_wide(candidate, NULL);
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
    proton_profile_remove_wide(wide_path, NULL);
  }
}

static int proton_profile_resolve_directory_wide(const char *utf8_path,
                                                 wchar_t *out, size_t out_len) {
  wchar_t raw[PROTON_PROFILE_PATH_CHARS];
  if (!proton_profile_utf8_to_wide(utf8_path, raw, PROTON_PROFILE_PATH_CHARS)) {
    return 0;
  }
  HANDLE handle = CreateFileW(
      raw, FILE_READ_ATTRIBUTES,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
      OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
  if (handle == INVALID_HANDLE_VALUE) {
    return 0;
  }
  BY_HANDLE_FILE_INFORMATION info;
  int is_dir = GetFileInformationByHandle(handle, &info) &&
               (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
  DWORD len = 0;
  if (is_dir) {
    len = GetFinalPathNameByHandleW(handle, out, (DWORD)out_len,
                                    FILE_NAME_NORMALIZED | VOLUME_NAME_DOS);
  }
  CloseHandle(handle);
  if (!is_dir || len == 0 || len >= out_len) {
    return 0;
  }
  while (len > 0 && out[len - 1] == L'\\') {
    if (len >= 3 && out[len - 2] == L':' &&
        (len == 3 || (len == 7 && wcsncmp(out, L"\\\\?\\", 4) == 0))) {
      break;
    }
    out[--len] = L'\0';
  }
  return len > 0;
}

int proton_profile_storage_clear_sessions_in_profile(const char *root_cache_dir,
                                                     const char *profile_dir,
                                                     char *warning,
                                                     size_t warning_len) {
  if (warning != NULL && warning_len > 0) {
    warning[0] = '\0';
  }
  if (root_cache_dir == NULL || root_cache_dir[0] == '\0' ||
      profile_dir == NULL || profile_dir[0] == '\0') {
    return 1;
  }

  wchar_t resolved_root[PROTON_PROFILE_PATH_CHARS];
  wchar_t resolved_profile[PROTON_PROFILE_PATH_CHARS];
  if (!proton_profile_resolve_directory_wide(root_cache_dir, resolved_root,
                                             PROTON_PROFILE_PATH_CHARS) ||
      !proton_profile_resolve_directory_wide(profile_dir, resolved_profile,
                                             PROTON_PROFILE_PATH_CHARS)) {
    return 1;
  }

  size_t root_len = wcslen(resolved_root);
  size_t profile_len = wcslen(resolved_profile);
  int is_strict_descendant =
      profile_len > root_len &&
      _wcsnicmp(resolved_root, resolved_profile, root_len) == 0 &&
      (resolved_root[root_len - 1] == L'\\' ||
       resolved_profile[root_len] == L'\\');
  if (!is_strict_descendant) {
    return 1;
  }

  wchar_t sessions_path[PROTON_PROFILE_PATH_CHARS];
  const wchar_t *sep =
      (profile_len > 0 && resolved_profile[profile_len - 1] == L'\\') ? L""
                                                                      : L"\\";
  if (_snwprintf_s(sessions_path, PROTON_PROFILE_PATH_CHARS, _TRUNCATE,
                   L"%ls%lsSessions", resolved_profile, sep) < 0) {
    if (warning != NULL && warning_len > 0) {
      char display[PROTON_PROFILE_WARNING_BYTES];
      proton_profile_wide_to_utf8_display(resolved_profile, display,
                                          sizeof(display));
      snprintf(warning, warning_len,
               "failed to build Sessions path under %s (Win32 error %lu)",
               display, (unsigned long)ERROR_FILENAME_EXCED_RANGE);
    }
    return 0;
  }

  DWORD attrs = GetFileAttributesW(sessions_path);
  if (attrs == INVALID_FILE_ATTRIBUTES) {
    DWORD err = GetLastError();
    if (err == ERROR_FILE_NOT_FOUND || err == ERROR_PATH_NOT_FOUND) {
      return 1;
    }
    if (warning != NULL && warning_len > 0) {
      char display[PROTON_PROFILE_WARNING_BYTES];
      proton_profile_wide_to_utf8_display(sessions_path, display,
                                          sizeof(display));
      snprintf(warning, warning_len,
               "failed to inspect %s (Win32 error %lu)", display,
               (unsigned long)err);
    }
    return 0;
  }

  proton_profile_remove_failure_t failure = {0};
  proton_profile_remove_wide(sessions_path, &failure);
  if (failure.failed) {
    if (warning != NULL && warning_len > 0) {
      snprintf(warning, warning_len,
               "failed to remove %s (Win32 error %lu)", failure.path,
               (unsigned long)failure.error_code);
    }
    return 0;
  }
  return 1;
}

#else

#include <dirent.h>
#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

#define PROTON_PROFILE_PATH_BYTES 4096

typedef struct {
  int failed;
  int errnum;
  char path[PROTON_PROFILE_WARNING_BYTES];
} proton_profile_remove_failure_t;

static void proton_profile_record_posix_failure(
    proton_profile_remove_failure_t *failure, const char *path, int errnum) {
  if (failure == NULL || failure->failed) {
    return;
  }
  if (errnum == ENOENT) {
    return;
  }
  failure->failed = 1;
  failure->errnum = errnum;
  snprintf(failure->path, sizeof(failure->path), "%s",
           path != NULL ? path : "<unknown>");
}

static void proton_profile_remove_path(
    const char *path, proton_profile_remove_failure_t *failure) {
  struct stat info;
  if (lstat(path, &info) != 0) {
    proton_profile_record_posix_failure(failure, path, errno);
    return;
  }
  if (!S_ISDIR(info.st_mode) || S_ISLNK(info.st_mode)) {
    if (unlink(path) != 0) {
      proton_profile_record_posix_failure(failure, path, errno);
    }
    return;
  }

  DIR *directory = opendir(path);
  if (directory != NULL) {
    for (;;) {
      errno = 0;
      struct dirent *entry = readdir(directory);
      if (entry == NULL) {
        if (errno != 0) {
          proton_profile_record_posix_failure(failure, path, errno);
        }
        break;
      }
      if (strcmp(entry->d_name, ".") == 0 ||
          strcmp(entry->d_name, "..") == 0) {
        continue;
      }
      char child[PROTON_PROFILE_PATH_BYTES];
      int written = snprintf(child, sizeof(child), "%s/%s", path,
                             entry->d_name);
      if (written > 0 && (size_t)written < sizeof(child)) {
        proton_profile_remove_path(child, failure);
      } else {
        proton_profile_record_posix_failure(failure, path, ENAMETOOLONG);
      }
    }
    closedir(directory);
  } else {
    proton_profile_record_posix_failure(failure, path, errno);
  }
  if (rmdir(path) != 0) {
    proton_profile_record_posix_failure(failure, path, errno);
  }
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
    proton_profile_remove_path(path, NULL);
  }
}

static int proton_profile_resolve_directory_posix(const char *path, char *out,
                                                  size_t out_len) {
  if (path == NULL || path[0] == '\0') {
    return 0;
  }
  char *resolved = realpath(path, NULL);
  if (resolved == NULL) {
    return 0;
  }
  struct stat info;
  int is_dir = stat(resolved, &info) == 0 && S_ISDIR(info.st_mode);
  size_t len = strlen(resolved);
  while (len > 1 && resolved[len - 1] == '/') {
    len--;
  }
  if (!is_dir || len == 0 || len >= out_len) {
    free(resolved);
    return 0;
  }
  memcpy(out, resolved, len);
  out[len] = '\0';
  free(resolved);
  return 1;
}

int proton_profile_storage_clear_sessions_in_profile(const char *root_cache_dir,
                                                     const char *profile_dir,
                                                     char *warning,
                                                     size_t warning_len) {
  if (warning != NULL && warning_len > 0) {
    warning[0] = '\0';
  }
  if (root_cache_dir == NULL || root_cache_dir[0] == '\0' ||
      profile_dir == NULL || profile_dir[0] == '\0') {
    return 1;
  }

  char resolved_root[PROTON_PROFILE_PATH_BYTES];
  char resolved_profile[PROTON_PROFILE_PATH_BYTES];
  if (!proton_profile_resolve_directory_posix(root_cache_dir, resolved_root,
                                              sizeof(resolved_root)) ||
      !proton_profile_resolve_directory_posix(profile_dir, resolved_profile,
                                              sizeof(resolved_profile))) {
    return 1;
  }

  size_t root_len = strlen(resolved_root);
  size_t profile_len = strlen(resolved_profile);
  int is_strict_descendant =
      profile_len > root_len &&
      strncmp(resolved_root, resolved_profile, root_len) == 0 &&
      (resolved_root[root_len - 1] == '/' || resolved_profile[root_len] == '/');
  if (!is_strict_descendant) {
    return 1;
  }

  char sessions_path[PROTON_PROFILE_PATH_BYTES];
  const char *sep =
      (profile_len > 0 && resolved_profile[profile_len - 1] == '/') ? "" : "/";
  int written = snprintf(sessions_path, sizeof(sessions_path), "%s%sSessions",
                         resolved_profile, sep);
  if (written <= 0 || (size_t)written >= sizeof(sessions_path)) {
    if (warning != NULL && warning_len > 0) {
      snprintf(warning, warning_len,
               "failed to build Sessions path under %s (errno %d: %s)",
               resolved_profile, ENAMETOOLONG, strerror(ENAMETOOLONG));
    }
    return 0;
  }

  struct stat info;
  if (lstat(sessions_path, &info) != 0) {
    int err = errno;
    if (err == ENOENT || err == ENOTDIR) {
      return 1;
    }
    if (warning != NULL && warning_len > 0) {
      snprintf(warning, warning_len, "failed to inspect %s (errno %d: %s)",
               sessions_path, err, strerror(err));
    }
    return 0;
  }

  proton_profile_remove_failure_t failure = {0};
  proton_profile_remove_path(sessions_path, &failure);
  if (failure.failed) {
    if (warning != NULL && warning_len > 0) {
      snprintf(warning, warning_len, "failed to remove %s (errno %d: %s)",
               failure.path, failure.errnum, strerror(failure.errnum));
    }
    return 0;
  }
  return 1;
}

#endif

void proton_profile_storage_clear_browser_sessions(const char *root_cache_dir) {
  proton_profile_storage_clear_warning();
  if (root_cache_dir == NULL || root_cache_dir[0] == '\0') {
    return;
  }
  char *cache_path = proton_profile_global_cache_path();
  if (cache_path == NULL || cache_path[0] == '\0') {
    free(cache_path);
    return;
  }
  char warning[PROTON_PROFILE_WARNING_BYTES] = {0};
  if (!proton_profile_storage_clear_sessions_in_profile(
          root_cache_dir, cache_path, warning, sizeof(warning)) &&
      warning[0] != '\0') {
    proton_profile_storage_set_warning(warning);
  }
  free(cache_path);
}
