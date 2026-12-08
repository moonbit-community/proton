#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#elif !defined(_WIN32)
#define _XOPEN_SOURCE 700
#endif

#include "../../src/engine/cef_common/profile_storage.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(c)                                                               \
  do {                                                                         \
    if (!(c)) {                                                                \
      result = __LINE__;                                                       \
      goto cleanup;                                                            \
    }                                                                          \
  } while (0)

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <winioctl.h>
#include <wchar.h>

#define TEST_PATH_CHARS 4096

typedef struct {
  ULONG ReparseTag;
  USHORT ReparseDataLength;
  USHORT Reserved;
  USHORT SubstituteNameOffset;
  USHORT SubstituteNameLength;
  USHORT PrintNameOffset;
  USHORT PrintNameLength;
  WCHAR PathBuffer[1];
} proton_test_mount_point_reparse_t;

static int test_utf8_to_wide(const char *utf8, wchar_t *out, size_t out_len) {
  return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8, -1, out,
                             (int)out_len) > 0;
}

static int test_path_exists(const char *utf8) {
  wchar_t wide[TEST_PATH_CHARS];
  if (!test_utf8_to_wide(utf8, wide, TEST_PATH_CHARS)) {
    return 0;
  }
  return GetFileAttributesW(wide) != INVALID_FILE_ATTRIBUTES;
}

static int test_mkdir(const char *utf8) {
  wchar_t wide[TEST_PATH_CHARS];
  if (!test_utf8_to_wide(utf8, wide, TEST_PATH_CHARS)) {
    return 0;
  }
  if (CreateDirectoryW(wide, NULL)) {
    return 1;
  }
  return GetLastError() == ERROR_ALREADY_EXISTS;
}

static int test_write_file(const char *utf8, const char *content) {
  wchar_t wide[TEST_PATH_CHARS];
  if (!test_utf8_to_wide(utf8, wide, TEST_PATH_CHARS)) {
    return 0;
  }
  HANDLE f = CreateFileW(wide, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL, NULL);
  if (f == INVALID_HANDLE_VALUE) {
    return 0;
  }
  DWORD written = 0;
  DWORD len = (DWORD)strlen(content);
  int ok = WriteFile(f, content, len, &written, NULL) && written == len;
  CloseHandle(f);
  return ok;
}

static int test_set_readonly(const char *utf8, int readonly) {
  wchar_t wide[TEST_PATH_CHARS];
  if (!test_utf8_to_wide(utf8, wide, TEST_PATH_CHARS)) {
    return 0;
  }
  DWORD attrs = GetFileAttributesW(wide);
  if (attrs == INVALID_FILE_ATTRIBUTES) {
    return 0;
  }
  if (readonly) {
    attrs |= FILE_ATTRIBUTE_READONLY;
  } else {
    attrs &= ~((DWORD)FILE_ATTRIBUTE_READONLY);
  }
  return SetFileAttributesW(wide, attrs) != 0;
}

static int test_create_junction(const char *junction_utf8,
                                const char *target_utf8) {
  wchar_t junction_wide[TEST_PATH_CHARS];
  wchar_t target_raw[TEST_PATH_CHARS];
  wchar_t target_full[TEST_PATH_CHARS];
  if (!test_utf8_to_wide(junction_utf8, junction_wide, TEST_PATH_CHARS) ||
      !test_utf8_to_wide(target_utf8, target_raw, TEST_PATH_CHARS)) {
    return 0;
  }
  DWORD full_len = GetFullPathNameW(target_raw, TEST_PATH_CHARS, target_full, NULL);
  if (full_len == 0 || full_len >= TEST_PATH_CHARS) {
    return 0;
  }
  if (!CreateDirectoryW(junction_wide, NULL)) {
    return 0;
  }
  wchar_t subst[TEST_PATH_CHARS];
  if (_snwprintf_s(subst, TEST_PATH_CHARS, _TRUNCATE, L"\\??\\%ls",
                   target_full) < 0) {
    RemoveDirectoryW(junction_wide);
    return 0;
  }
  USHORT subst_bytes = (USHORT)(wcslen(subst) * sizeof(wchar_t));
  USHORT print_bytes = (USHORT)(wcslen(target_full) * sizeof(wchar_t));
  size_t data_bytes = 8u + subst_bytes + sizeof(wchar_t) + print_bytes +
                      sizeof(wchar_t);
  size_t total_bytes = 8u + data_bytes;
  proton_test_mount_point_reparse_t *buf =
      (proton_test_mount_point_reparse_t *)calloc(1, total_bytes);
  if (buf == NULL) {
    RemoveDirectoryW(junction_wide);
    return 0;
  }
  buf->ReparseTag = IO_REPARSE_TAG_MOUNT_POINT;
  buf->ReparseDataLength = (USHORT)data_bytes;
  buf->SubstituteNameOffset = 0;
  buf->SubstituteNameLength = subst_bytes;
  buf->PrintNameOffset = (USHORT)(subst_bytes + sizeof(wchar_t));
  buf->PrintNameLength = print_bytes;
  memcpy(buf->PathBuffer, subst, subst_bytes + sizeof(wchar_t));
  memcpy((char *)buf->PathBuffer + buf->PrintNameOffset, target_full,
         print_bytes + sizeof(wchar_t));

  HANDLE h = CreateFileW(
      junction_wide, GENERIC_WRITE, 0, NULL, OPEN_EXISTING,
      FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, NULL);
  if (h == INVALID_HANDLE_VALUE) {
    free(buf);
    RemoveDirectoryW(junction_wide);
    return 0;
  }
  DWORD returned = 0;
  int ok = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, buf, (DWORD)total_bytes,
                           NULL, 0, &returned, NULL) != 0;
  CloseHandle(h);
  free(buf);
  if (!ok) {
    RemoveDirectoryW(junction_wide);
  }
  return ok;
}

int32_t proton_test_profile_storage_sessions(void) {
  int result = 0;
  char base[TEST_PATH_CHARS] = {0};
  char error[256] = {0};
  char warning[1024] = {0};
  char root[TEST_PATH_CHARS] = {0};
  char root2[TEST_PATH_CHARS] = {0};
  char outside[TEST_PATH_CHARS] = {0};
  char p[TEST_PATH_CHARS] = {0};
  char ro_file[TEST_PATH_CHARS] = {0};
  int ro_created = 0;

  CHECK(proton_profile_storage_create_temporary(base, sizeof(base), error,
                                                sizeof(error)));
  snprintf(root, sizeof(root), "%s\\cache", base);
  snprintf(root2, sizeof(root2), "%s\\cache2", base);
  snprintf(outside, sizeof(outside), "%s\\outside-profile", base);
  CHECK(test_mkdir(root));
  CHECK(test_mkdir(root2));
  CHECK(test_mkdir(outside));

  /* 1. Normal child profile removes Sessions and preserves cookies & siblings. */
  char def_profile[TEST_PATH_CHARS] = {0};
  snprintf(def_profile, sizeof(def_profile), "%s\\Default", root);
  CHECK(test_mkdir(def_profile));
  snprintf(p, sizeof(p), "%s\\Sessions", def_profile);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s\\Sessions\\Session_1", def_profile);
  CHECK(test_write_file(p, "tab"));
  snprintf(p, sizeof(p), "%s\\Network", def_profile);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s\\Network\\Cookies", def_profile);
  CHECK(test_write_file(p, "cookie"));

  char sibling[TEST_PATH_CHARS] = {0};
  snprintf(sibling, sizeof(sibling), "%s\\Profile 1", root);
  CHECK(test_mkdir(sibling));
  snprintf(p, sizeof(p), "%s\\Sessions", sibling);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s\\Sessions\\keep.txt", sibling);
  CHECK(test_write_file(p, "keep"));

  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, def_profile, warning, sizeof(warning)) == 1);
  CHECK(warning[0] == '\0');
  snprintf(p, sizeof(p), "%s\\Sessions", def_profile);
  CHECK(!test_path_exists(p));
  snprintf(p, sizeof(p), "%s\\Network\\Cookies", def_profile);
  CHECK(test_path_exists(p));
  snprintf(p, sizeof(p), "%s\\Sessions\\keep.txt", sibling);
  CHECK(test_path_exists(p));

  /* 2. Absent Sessions directory succeeds with no warning. */
  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, def_profile, warning, sizeof(warning)) == 1);
  CHECK(warning[0] == '\0');

  /* 3. Equal-to-root and sibling-prefix paths are skipped. */
  snprintf(p, sizeof(p), "%s\\Sessions", root);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s\\Sessions\\root_keep.txt", root);
  CHECK(test_write_file(p, "keep"));
  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, root, warning, sizeof(warning)) == 1);
  CHECK(test_path_exists(p));

  char root2_profile[TEST_PATH_CHARS] = {0};
  snprintf(root2_profile, sizeof(root2_profile), "%s\\Default", root2);
  CHECK(test_mkdir(root2_profile));
  snprintf(p, sizeof(p), "%s\\Sessions", root2_profile);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s\\Sessions\\prefix_keep.txt", root2_profile);
  CHECK(test_write_file(p, "keep"));
  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, root2_profile, warning, sizeof(warning)) == 1);
  CHECK(test_path_exists(p));

  /* 4. Directory junction inside cache root pointing outside must NOT delete
     the outside profile's Sessions directory. */
  snprintf(p, sizeof(p), "%s\\Sessions", outside);
  CHECK(test_mkdir(p));
  char outside_session[TEST_PATH_CHARS] = {0};
  snprintf(outside_session, sizeof(outside_session),
           "%s\\Sessions\\outside_session.txt", outside);
  CHECK(test_write_file(outside_session, "do-not-delete"));
  char junction_profile[TEST_PATH_CHARS] = {0};
  snprintf(junction_profile, sizeof(junction_profile), "%s\\JunctionProfile",
           root);
  CHECK(test_create_junction(junction_profile, outside));
  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, junction_profile, warning, sizeof(warning)) == 1);
  CHECK(warning[0] == '\0');
  CHECK(test_path_exists(outside_session));

  /* 5. Read-only Session_* file reports failure with path and Win32 error 5. */
  snprintf(p, sizeof(p), "%s\\Sessions", def_profile);
  CHECK(test_mkdir(p));
  snprintf(ro_file, sizeof(ro_file), "%s\\Sessions\\Session_ro", def_profile);
  CHECK(test_write_file(ro_file, "readonly"));
  CHECK(test_set_readonly(ro_file, 1));
  ro_created = 1;

  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, def_profile, warning, sizeof(warning)) == 0);
  CHECK(warning[0] != '\0');
  CHECK(strstr(warning, "Session_ro") != NULL);
  CHECK(strstr(warning, "Win32 error 5") != NULL);

cleanup:
  if (ro_created) {
    (void)test_set_readonly(ro_file, 0);
  }
  if (base[0] != '\0') {
    proton_profile_storage_remove_temporary(base);
  }
  return result;
}

#else

#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

#define TEST_PATH_BYTES 4096

static int test_path_exists(const char *path) {
  struct stat info;
  return lstat(path, &info) == 0;
}

static int test_mkdir(const char *path) {
  return mkdir(path, 0700) == 0 || errno == EEXIST;
}

static int test_write_file(const char *path, const char *content) {
  FILE *f = fopen(path, "wb");
  if (f == NULL) {
    return 0;
  }
  size_t len = strlen(content);
  int ok = fwrite(content, 1, len, f) == len;
  fclose(f);
  return ok;
}

int32_t proton_test_profile_storage_sessions(void) {
  int result = 0;
  char base[TEST_PATH_BYTES] = {0};
  char error[256] = {0};
  char warning[1024] = {0};
  char root[TEST_PATH_BYTES] = {0};
  char root2[TEST_PATH_BYTES] = {0};
  char outside[TEST_PATH_BYTES] = {0};
  char p[TEST_PATH_BYTES] = {0};
  char ro_dir[TEST_PATH_BYTES] = {0};
  int ro_chmod = 0;

  CHECK(proton_profile_storage_create_temporary(base, sizeof(base), error,
                                                sizeof(error)));
  snprintf(root, sizeof(root), "%s/cache", base);
  snprintf(root2, sizeof(root2), "%s/cache2", base);
  snprintf(outside, sizeof(outside), "%s/outside-profile", base);
  CHECK(test_mkdir(root));
  CHECK(test_mkdir(root2));
  CHECK(test_mkdir(outside));

  /* 1. Normal child profile removes Sessions and preserves cookies & siblings. */
  char def_profile[TEST_PATH_BYTES] = {0};
  snprintf(def_profile, sizeof(def_profile), "%s/Default", root);
  CHECK(test_mkdir(def_profile));
  snprintf(p, sizeof(p), "%s/Sessions", def_profile);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s/Sessions/Session_1", def_profile);
  CHECK(test_write_file(p, "tab"));
  snprintf(p, sizeof(p), "%s/Network", def_profile);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s/Network/Cookies", def_profile);
  CHECK(test_write_file(p, "cookie"));

  char sibling[TEST_PATH_BYTES] = {0};
  snprintf(sibling, sizeof(sibling), "%s/Profile 1", root);
  CHECK(test_mkdir(sibling));
  snprintf(p, sizeof(p), "%s/Sessions", sibling);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s/Sessions/keep.txt", sibling);
  CHECK(test_write_file(p, "keep"));

  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, def_profile, warning, sizeof(warning)) == 1);
  CHECK(warning[0] == '\0');
  snprintf(p, sizeof(p), "%s/Sessions", def_profile);
  CHECK(!test_path_exists(p));
  snprintf(p, sizeof(p), "%s/Network/Cookies", def_profile);
  CHECK(test_path_exists(p));
  snprintf(p, sizeof(p), "%s/Sessions/keep.txt", sibling);
  CHECK(test_path_exists(p));

  /* 2. Absent Sessions directory succeeds with no warning. */
  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, def_profile, warning, sizeof(warning)) == 1);
  CHECK(warning[0] == '\0');

  /* 3. Equal-to-root and sibling-prefix paths are skipped. */
  snprintf(p, sizeof(p), "%s/Sessions", root);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s/Sessions/root_keep.txt", root);
  CHECK(test_write_file(p, "keep"));
  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, root, warning, sizeof(warning)) == 1);
  CHECK(test_path_exists(p));

  char root2_profile[TEST_PATH_BYTES] = {0};
  snprintf(root2_profile, sizeof(root2_profile), "%s/Default", root2);
  CHECK(test_mkdir(root2_profile));
  snprintf(p, sizeof(p), "%s/Sessions", root2_profile);
  CHECK(test_mkdir(p));
  snprintf(p, sizeof(p), "%s/Sessions/prefix_keep.txt", root2_profile);
  CHECK(test_write_file(p, "keep"));
  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, root2_profile, warning, sizeof(warning)) == 1);
  CHECK(test_path_exists(p));

  /* 4. Symlink inside cache root pointing outside must NOT delete outside
     profile's Sessions directory. */
  snprintf(p, sizeof(p), "%s/Sessions", outside);
  CHECK(test_mkdir(p));
  char outside_session[TEST_PATH_BYTES] = {0};
  snprintf(outside_session, sizeof(outside_session),
           "%s/Sessions/outside_session.txt", outside);
  CHECK(test_write_file(outside_session, "do-not-delete"));
  char symlink_profile[TEST_PATH_BYTES] = {0};
  snprintf(symlink_profile, sizeof(symlink_profile), "%s/SymlinkProfile", root);
  CHECK(symlink(outside, symlink_profile) == 0);
  CHECK(proton_profile_storage_clear_sessions_in_profile(
            root, symlink_profile, warning, sizeof(warning)) == 1);
  CHECK(warning[0] == '\0');
  CHECK(test_path_exists(outside_session));

  /* 5. Non-writable Sessions directory reports failure with path and errno. */
  if (geteuid() != 0) {
    snprintf(ro_dir, sizeof(ro_dir), "%s/Sessions", def_profile);
    CHECK(test_mkdir(ro_dir));
    snprintf(p, sizeof(p), "%s/Session_ro", ro_dir);
    CHECK(test_write_file(p, "readonly"));
    CHECK(chmod(ro_dir, 0500) == 0);
    ro_chmod = 1;

    CHECK(proton_profile_storage_clear_sessions_in_profile(
              root, def_profile, warning, sizeof(warning)) == 0);
    CHECK(warning[0] != '\0');
    CHECK(strstr(warning, "Session_ro") != NULL);
    CHECK(strstr(warning, "errno ") != NULL);
  }

cleanup:
  if (ro_chmod) {
    (void)chmod(ro_dir, 0700);
  }
  if (base[0] != '\0') {
    proton_profile_storage_remove_temporary(base);
  }
  return result;
}

#endif
