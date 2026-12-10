#include "proton_native.h"

#include "proton_handle.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Install-medium detection probes the filesystem, so this is needed on every
   Unix, not just the platform that implements an apply path. */
#if !defined(_WIN32)
#include <unistd.h>
#endif

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>
#include <fts.h>
#include <mach-o/dyld.h>
#include <libproc.h>
#include <dirent.h>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <unistd.h>
extern char **environ;
#elif defined(__linux__)
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/file.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <dirent.h>
extern char **environ;
#elif defined(_WIN32)
#include <windows.h>
#endif

#define PROTON_UPDATE_MAX_PATH 4096

/* Matches proton_updater.Version: three canonical decimal Int32 components. */
typedef struct {
  int32_t components[3];
} proton_update_version_t;

static int proton_update_parse_version(const char *text,
                                       proton_update_version_t *out) {
  if (text == NULL) {
    return 0;
  }
  for (int i = 0; i < 3; i++) {
    const char *start = text;
    int32_t value = 0;
    while (*text >= '0' && *text <= '9') {
      int digit = *text++ - '0';
      if (value > (INT32_MAX - digit) / 10) {
        return 0;
      }
      value = value * 10 + digit;
    }
    if (text == start || (text - start > 1 && *start == '0')) {
      return 0;
    }
    out->components[i] = value;
    if (i < 2) {
      if (*text++ != '.') {
        return 0;
      }
    }
  }
  return *text == '\0';
}

static int proton_update_compare_versions(proton_update_version_t a,
                                          proton_update_version_t b) {
  for (int i = 0; i < 3; i++) {
    if (a.components[i] != b.components[i]) {
      return a.components[i] > b.components[i] ? 1 : -1;
    }
  }
  return 0;
}

static void proton_update_format_version(proton_update_version_t version,
                                         char *out, size_t size) {
  snprintf(out, size, "%d.%d.%d", version.components[0],
           version.components[1], version.components[2]);
}

static char proton_update_previous[PROTON_UPDATE_MAX_PATH];
static char proton_update_override[PROTON_UPDATE_MAX_PATH];

static void proton_update_set_message(char *error, int32_t error_len,
                                      const char *message) {
  if (error == NULL || error_len <= 0) {
    return;
  }
  snprintf(error, (size_t)error_len, "%s", message != NULL ? message : "");
}

void proton_update_set_current_bundle_for_testing(const char *path) {
  if (path == NULL) {
    proton_update_override[0] = '\0';
    return;
  }
  snprintf(proton_update_override, sizeof(proton_update_override), "%s", path);
}

/* An application may only replace an installation it owns.

   A Flatpak or Snap image is mounted read-only and is updated by the system,
   so there is nothing an apply path could write. A distribution package is
   owned by dpkg or rpm, and replacing its files behind the package manager
   leaves the two disagreeing about what is installed -- the failure surfaces
   later, as a downgrade on the next system upgrade. Only an AppImage is a
   single file the user owns, which is why it is the one self-updatable Linux
   medium. Tauri draws the same line.

   macOS and Windows have a single supported shape each -- a bundle and an
   installed tree -- so detection only has work to do on Linux. */
typedef enum {
  PROTON_UPDATE_MEDIUM_OWNED = 0,
  PROTON_UPDATE_MEDIUM_APPIMAGE,
  PROTON_UPDATE_MEDIUM_FLATPAK,
  PROTON_UPDATE_MEDIUM_SNAP,
  PROTON_UPDATE_MEDIUM_SYSTEM_PACKAGE,
} proton_update_medium_t;

static char proton_update_medium_override[32];

void proton_update_set_medium_for_testing(const char *medium) {
  if (medium == NULL) {
    proton_update_medium_override[0] = '\0';
    return;
  }
  snprintf(proton_update_medium_override,
           sizeof(proton_update_medium_override), "%s", medium);
}

#if defined(__linux__)
static int proton_update_env_is_set(const char *name) {
  const char *value = getenv(name);
  return value != NULL && value[0] != '\0';
}
#endif

static proton_update_medium_t proton_update_detect_medium(void) {
  if (proton_update_medium_override[0] != '\0') {
    const char *value = proton_update_medium_override;
    if (strcmp(value, "appimage") == 0) {
      return PROTON_UPDATE_MEDIUM_APPIMAGE;
    }
    if (strcmp(value, "flatpak") == 0) {
      return PROTON_UPDATE_MEDIUM_FLATPAK;
    }
    if (strcmp(value, "snap") == 0) {
      return PROTON_UPDATE_MEDIUM_SNAP;
    }
    if (strcmp(value, "package") == 0) {
      return PROTON_UPDATE_MEDIUM_SYSTEM_PACKAGE;
    }
    return PROTON_UPDATE_MEDIUM_OWNED;
  }
#if defined(__linux__)
  /* Ordered most specific first: a Flatpak or Snap can also carry an
     unrelated APPIMAGE value inherited from whatever launched it. */
  if (access("/.flatpak-info", F_OK) == 0) {
    return PROTON_UPDATE_MEDIUM_FLATPAK;
  }
  if (proton_update_env_is_set("SNAP")) {
    return PROTON_UPDATE_MEDIUM_SNAP;
  }
  if (proton_update_env_is_set("APPIMAGE")) {
    return PROTON_UPDATE_MEDIUM_APPIMAGE;
  }
  /* Anything else on Linux is either package-managed or a development tree.
     Declining is the safe default in both cases: there is nothing an update
     could correctly replace. */
  return PROTON_UPDATE_MEDIUM_SYSTEM_PACKAGE;
#else
  return PROTON_UPDATE_MEDIUM_OWNED;
#endif
}

static const char *proton_update_medium_message(
    proton_update_medium_t medium) {
  switch (medium) {
  case PROTON_UPDATE_MEDIUM_FLATPAK:
    return "this application is installed as a Flatpak; updates are applied "
           "by the Flatpak client, not by the application";
  case PROTON_UPDATE_MEDIUM_SNAP:
    return "this application is installed as a Snap; updates are applied by "
           "snapd, not by the application";
  case PROTON_UPDATE_MEDIUM_SYSTEM_PACKAGE:
    return "this application was not installed as an AppImage; updates are "
           "applied by whichever package manager installed it";
  default:
    return "";
  }
}

/* Fails the apply path when the running installation is not ours to replace.
   Checked before any bytes are downloaded or staged, so a managed install
   reports the reason instead of doing throwaway work. */
static int32_t proton_update_require_owned_medium(char *error,
                                                  int32_t error_len) {
  proton_update_medium_t medium = proton_update_detect_medium();
  if (medium == PROTON_UPDATE_MEDIUM_OWNED ||
      medium == PROTON_UPDATE_MEDIUM_APPIMAGE) {
    return PROTON_OK;
  }
  proton_update_set_message(error, error_len,
                            proton_update_medium_message(medium));
  return PROTON_ERR_UNSUPPORTED;
}

/* Linux AppImage apply path.

   An AppImage is a single file the user owns, so replacing it is a file
   rename instead of a bundle swap. The staging machinery mirrors the macOS
   path -- a private same-directory archive, chunked writes, a handle table --
   because it solves the same problem: keeping the downloaded bytes
   untampered from first write through final rename.

   Version tracking reads the packaged metadata from the mounted, read-only
   AppImage filesystem and maintains a mutable sidecar only as a cross-process
   coordination cache while the old image is still running. */
#if defined(__linux__)

#define PROTON_UPDATE_MAX_STAGES 8
static proton_update_version_t proton_update_installed_version = {{0}};
typedef struct {
  uint32_t generation;
  int occupied;
  int destroyed;
  pthread_t owner_thread;
  int fd;
  int64_t expected_size;
  int64_t written_size;
  proton_update_version_t target_version;
  char staging[PROTON_UPDATE_MAX_PATH];
} proton_update_stage_slot_t;

static proton_update_stage_slot_t
    g_update_stages[PROTON_UPDATE_MAX_STAGES];
static pthread_mutex_t g_update_stage_mutex = PTHREAD_MUTEX_INITIALIZER;

static proton_update_stage_id_t proton_update_make_stage_handle(
    uint32_t generation, uint32_t index) {
  uint64_t raw =
      proton_make_handle(PROTON_HANDLE_TYPE_UPDATE_STAGE, generation, index);
  return (proton_update_stage_id_t)raw;
}

static void proton_update_stage_release(proton_update_stage_slot_t *slot,
                                        int remove_staging) {
  if (slot->fd >= 0) {
    (void)close(slot->fd);
    slot->fd = -1;
  }
  if (remove_staging && slot->staging[0] != '\0') {
    (void)unlink(slot->staging);
  }
  pthread_mutex_lock(&g_update_stage_mutex);
  slot->staging[0] = '\0';
  slot->occupied = 0;
  slot->destroyed = 1;
  slot->expected_size = 0;
  slot->written_size = 0;
  slot->target_version = (proton_update_version_t){{0}};
  pthread_mutex_unlock(&g_update_stage_mutex);
}

static int32_t proton_update_get_stage(proton_update_stage_id_t handle,
                                       proton_update_stage_slot_t **out_slot,
                                       char *error, int32_t error_len) {
  uint64_t raw = (uint64_t)handle;
  pthread_mutex_lock(&g_update_stage_mutex);
  if (handle == PROTON_INVALID_HANDLE ||
      proton_handle_type(raw) != PROTON_HANDLE_TYPE_UPDATE_STAGE) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage handle is invalid");
    return PROTON_ERR_INVALID_HANDLE;
  }
  uint32_t index = proton_handle_index(raw);
  uint32_t generation = proton_handle_generation(raw);
  if (index >= PROTON_UPDATE_MAX_STAGES) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage handle is out of range");
    return PROTON_ERR_INVALID_HANDLE;
  }
  proton_update_stage_slot_t *slot = &g_update_stages[index];
  if (!slot->occupied || slot->generation != generation) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage handle is stale");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (slot->destroyed) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage has been aborted");
    return PROTON_ERR_DESTROYED;
  }
  if (!pthread_equal(slot->owner_thread, pthread_self())) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(
        error, error_len,
        "the update stage is owned by a different thread");
    return PROTON_ERR_WRONG_THREAD;
  }
  pthread_mutex_unlock(&g_update_stage_mutex);
  *out_slot = slot;
  return PROTON_OK;
}

/* Returns the AppImage path from the APPIMAGE environment variable. */
static int proton_update_running_appimage(char *out, size_t out_len) {
  if (proton_update_override[0] != '\0') {
    snprintf(out, out_len, "%s", proton_update_override);
    return 1;
  }
  const char *appimage = getenv("APPIMAGE");
  if (appimage == NULL || appimage[0] == '\0') {
    return 0;
  }
  snprintf(out, out_len, "%s", appimage);
  return 1;
}

/* Returns the parent directory of a path. */
static int proton_update_parent_path(const char *path, char *out,
                                     size_t out_len) {
  const char *slash = strrchr(path, '/');
  if (slash == NULL) {
    return 0;
  }
  size_t length = slash == path ? 1 : (size_t)(slash - path);
  if (length >= out_len) {
    return 0;
  }
  memcpy(out, path, length);
  out[length] = '\0';
  return 1;
}

/* Appends a fixed suffix without accepting a truncated filesystem path. */
static int proton_update_append_path(const char *path, const char *suffix,
                                     char *out, size_t out_len) {
  size_t path_len = strlen(path);
  size_t suffix_len = strlen(suffix);
  if (path_len >= out_len || suffix_len >= out_len - path_len) {
    return 0;
  }
  memcpy(out, path, path_len);
  memcpy(out + path_len, suffix, suffix_len + 1);
  return 1;
}

/* Reads an application version file. A missing coordination file is 0.0.0; malformed
   contents are an error because silently resetting the rollback anchor would
   make every signed historical release appear current again. */
static int proton_update_read_version_file(const char *path, int optional,
                                            proton_update_version_t *out_version) {
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0) {
    if (!optional || errno != ENOENT) {
      return 0;
    }
    *out_version = (proton_update_version_t){{0}};
    return 1;
  }
  char buffer[64];
  ssize_t n = read(fd, buffer, sizeof(buffer) - 1);
  close(fd);
  if (n <= 0) {
    return 0;
  }
  buffer[n] = '\0';
  if (buffer[n - 1] == '\n') {
    buffer[--n] = '\0';
  }
  return proton_update_parse_version(buffer, out_version);
}

static int proton_update_version_sidecar(const char *appimage_path, char *out,
                                          size_t out_len) {
  return proton_update_append_path(appimage_path, ".proton-version", out,
                                   out_len);
}

/* Atomically advances the mutable cross-process coordination cache. The
   packaged version remains authoritative across launches; taking the maximum
   of both prevents lowering this cache from enabling a rollback. */
static int proton_update_write_version_sidecar(const char *appimage_path,
                                                proton_update_version_t version) {
  char sidecar[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_version_sidecar(appimage_path, sidecar,
                                      sizeof(sidecar))) {
    return 0;
  }
  char next[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_append_path(sidecar, ".next", next, sizeof(next))) {
    return 0;
  }
  (void)unlink(next);
  int fd = open(next, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW,
                S_IRUSR | S_IWUSR);
  if (fd < 0) {
    return 0;
  }
  char buffer[64];
  proton_update_format_version(version, buffer, sizeof(buffer));
  int length = (int)strlen(buffer);
  int ok = write(fd, buffer, (size_t)length) == (ssize_t)length &&
           fsync(fd) == 0;
  if (close(fd) != 0) {
    ok = 0;
  }
  if (!ok || rename(next, sidecar) != 0) {
    (void)unlink(next);
    return 0;
  }
  return 1;
}

/* Reads the version embedded in the mounted AppImage. The package builder
   writes it into the read-only squashfs, so it is part of the authenticated
   artifact rather than a mutable sidecar beside it. Deriving the resource
   path from /proc/self/exe avoids trusting an inherited APPDIR value. The
   native test override bypasses reading the running executable. */
static int proton_update_read_packaged_version(proton_update_version_t *out_version) {
  proton_update_version_t packaged_version = {{0}};
  if (proton_update_override[0] == '\0') {
    char executable[PROTON_UPDATE_MAX_PATH];
    ssize_t length = readlink("/proc/self/exe", executable,
                              sizeof(executable) - 1);
    if (length <= 0 || (size_t)length >= sizeof(executable)) {
      return 0;
    }
    executable[length] = '\0';
    char bin_dir[PROTON_UPDATE_MAX_PATH];
    char usr_dir[PROTON_UPDATE_MAX_PATH];
    if (!proton_update_parent_path(executable, bin_dir, sizeof(bin_dir)) ||
        !proton_update_parent_path(bin_dir, usr_dir, sizeof(usr_dir))) {
      return 0;
    }
    char embedded[PROTON_UPDATE_MAX_PATH];
    if (!proton_update_append_path(
            usr_dir, "/Resources/proton-update-version", embedded,
            sizeof(embedded))) {
      return 0;
    }
    if (!proton_update_read_version_file(embedded, 0, &packaged_version)) {
      return 0;
    }
  }
  *out_version = packaged_version;
  return 1;
}

static int proton_update_read_version(const char *appimage_path,
                                       proton_update_version_t *out_version) {
  proton_update_version_t packaged_version = {{0}};
  if (!proton_update_read_packaged_version(&packaged_version)) {
    return 0;
  }
  char sidecar[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_version_sidecar(appimage_path, sidecar,
                                      sizeof(sidecar))) {
    return 0;
  }
  proton_update_version_t coordinated_version = {{0}};
  if (!proton_update_read_version_file(sidecar, 1, &coordinated_version)) {
    return 0;
  }
  *out_version = proton_update_compare_versions(packaged_version, coordinated_version) > 0
                      ? packaged_version
                      : coordinated_version;
  return 1;
}

/* Acquires a cross-process flock beside the AppImage. */
static int32_t proton_update_acquire_commit_lock(const char *appimage_path,
                                                 int *out_fd, char *error,
                                                 int32_t error_len) {
  char lock_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_append_path(appimage_path, ".proton-update.lock",
                                 lock_path, sizeof(lock_path))) {
    proton_update_set_message(error, error_len,
                              "the update commit lock path is too long");
    return PROTON_ERR_PLATFORM;
  }
  int fd = open(lock_path, O_WRONLY | O_CREAT | O_CLOEXEC | O_NOFOLLOW,
                S_IRUSR | S_IWUSR);
  if (fd < 0) {
    proton_update_set_message(error, error_len,
                              "failed to open the update commit lock");
    return PROTON_ERR_PLATFORM;
  }
  struct stat info;
  if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) ||
      info.st_uid != geteuid()) {
    close(fd);
    proton_update_set_message(error, error_len,
                              "the update commit lock is not a private file");
    return PROTON_ERR_PLATFORM;
  }
  if (fchmod(fd, S_IRUSR | S_IWUSR) != 0) {
    close(fd);
    proton_update_set_message(error, error_len,
                              "the update commit lock cannot be made private");
    return PROTON_ERR_PLATFORM;
  }
  if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
    close(fd);
    proton_update_set_message(error, error_len,
                              "failed to acquire the update commit lock");
    return PROTON_ERR_UPDATE_BUSY;
  }
  *out_fd = fd;
  return PROTON_OK;
}

int32_t proton_update_stage_begin_version(
    const char *parent_dir, int64_t expected_size, const char *target_version_text,
    proton_update_stage_id_t *out_stage, char *error, int32_t error_len) {
  proton_update_version_t target_version;
  if (!proton_update_parse_version(target_version_text, &target_version)) {
    proton_update_set_message(error, error_len, "the target version must be major.minor.patch");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (out_stage != NULL) {
    *out_stage = PROTON_INVALID_HANDLE;
  }
  int32_t medium_status = proton_update_require_owned_medium(error, error_len);
  if (medium_status != PROTON_OK) {
    return medium_status;
  }
  /* Only an AppImage is self-updatable on Linux. */
  proton_update_medium_t medium = proton_update_detect_medium();
  if (medium != PROTON_UPDATE_MEDIUM_APPIMAGE) {
    proton_update_set_message(
        error, error_len,
        "self-update is only available for AppImage installs on Linux");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (parent_dir != NULL && parent_dir[0] != '\0' && parent_dir[0] != '/') {
    proton_update_set_message(error, error_len,
                              "the staging parent directory must be absolute");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  char appimage_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_appimage(appimage_path,
                                      sizeof(appimage_path))) {
    proton_update_set_message(error, error_len,
                              "the APPIMAGE path is not set");
    return PROTON_ERR_PLATFORM;
  }
  /* The staging file goes beside the AppImage so the final rename is atomic
     on the same filesystem. */
  char stage_dir[PROTON_UPDATE_MAX_PATH];
  if (parent_dir != NULL && parent_dir[0] != '\0') {
    snprintf(stage_dir, sizeof(stage_dir), "%s", parent_dir);
  } else {
    if (!proton_update_parent_path(appimage_path, stage_dir,
                                   sizeof(stage_dir))) {
      proton_update_set_message(error, error_len,
                                "failed to determine the AppImage directory");
      return PROTON_ERR_PLATFORM;
    }
  }
  pthread_mutex_lock(&g_update_stage_mutex);
  uint32_t index = 0;
  int found = 0;
  for (uint32_t i = 0; i < PROTON_UPDATE_MAX_STAGES; i++) {
    if (!g_update_stages[i].occupied) {
      index = i;
      found = 1;
      break;
    }
  }
  if (!found) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "too many concurrent update stages");
    return PROTON_ERR_UPDATE_BUSY;
  }
  proton_update_stage_slot_t *slot = &g_update_stages[index];
  uint32_t generation = proton_next_handle_generation(slot->generation);
  memset(slot, 0, sizeof(*slot));
  slot->generation = generation;
  slot->occupied = 1;
  slot->destroyed = 0;
  slot->owner_thread = pthread_self();
  slot->fd = -1;
  slot->expected_size = expected_size;
  slot->written_size = 0;
  slot->target_version = target_version;
  pthread_mutex_unlock(&g_update_stage_mutex);
  if (!proton_update_append_path(stage_dir, "/.proton-update-XXXXXX",
                                 slot->staging, sizeof(slot->staging))) {
    proton_update_set_message(error, error_len,
                              "the update staging path is too long");
    proton_update_stage_release(slot, 0);
    return PROTON_ERR_PLATFORM;
  }
  int fd = mkstemp(slot->staging);
  if (fd < 0) {
    proton_update_set_message(error, error_len,
                              "failed to create a staging file");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  /* Keep the file on disk so we can rename it into place during install. */
  slot->fd = fd;
  if (out_stage != NULL) {
    *out_stage = proton_update_make_stage_handle(generation, index);
  }
  return PROTON_OK;
}

int32_t proton_update_stage_write(
    proton_update_stage_id_t stage, const char *chunk, int32_t chunk_len,
    char *error, int32_t error_len) {
  proton_update_stage_slot_t *slot = NULL;
  int32_t status =
      proton_update_get_stage(stage, &slot, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  if (chunk == NULL || chunk_len < 0) {
    proton_update_set_message(error, error_len, "invalid chunk");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (slot->expected_size > 0 &&
      slot->written_size + (int64_t)chunk_len > slot->expected_size) {
    proton_update_set_message(error, error_len,
                              "the update stage overflowed its expected size");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  ssize_t written = write(slot->fd, chunk, (size_t)chunk_len);
  if (written != (ssize_t)chunk_len) {
    proton_update_set_message(error, error_len,
                              "failed to write to the staging file");
    return PROTON_ERR_PLATFORM;
  }
  slot->written_size += (int64_t)chunk_len;
  return PROTON_OK;
}

int32_t proton_update_stage_install_outcome(
    proton_update_stage_id_t stage, int32_t *out_outcome, char *error,
    int32_t error_len) {
  if (out_outcome != NULL) {
    *out_outcome = PROTON_UPDATE_INSTALLED;
  }
  proton_update_stage_slot_t *slot = NULL;
  int32_t status =
      proton_update_get_stage(stage, &slot, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  if (slot->expected_size > 0 && slot->written_size != slot->expected_size) {
    proton_update_set_message(
        error, error_len,
        "the update stage is incomplete; expected and written sizes differ");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  char appimage_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_appimage(appimage_path,
                                      sizeof(appimage_path))) {
    proton_update_set_message(error, error_len,
                              "the APPIMAGE path is not set");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  char staging_path[PROTON_UPDATE_MAX_PATH];
  char previous_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_append_path(appimage_path, ".proton-next", staging_path,
                                 sizeof(staging_path)) ||
      !proton_update_append_path(appimage_path, ".proton-previous",
                                 previous_path, sizeof(previous_path))) {
    proton_update_set_message(error, error_len,
                              "the AppImage update path is too long");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  /* Flush the staging file before rename. */
  if (fsync(slot->fd) != 0) {
    proton_update_set_message(error, error_len,
                              "failed to flush the staging file");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  /* Read the current version. */
  proton_update_version_t current_version = {{0}};
  if (!proton_update_read_version(appimage_path, &current_version)) {
    proton_update_set_message(error, error_len,
                              "failed to read the current version");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  proton_update_version_t target_version = slot->target_version;
  if (proton_update_compare_versions(target_version, current_version) < 0) {
    proton_update_set_message(
        error, error_len,
        "the staged update version is older than the installed application");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_UPDATE_ROLLBACK;
  }
  if (proton_update_compare_versions(target_version, current_version) == 0) {
    if (out_outcome != NULL) {
      *out_outcome = PROTON_UPDATE_ALREADY_INSTALLED;
    }
    proton_update_stage_release(slot, 1);
    return PROTON_OK;
  }
  /* Acquire the commit lock. */
  int lock_fd = -1;
  status = proton_update_acquire_commit_lock(appimage_path, &lock_fd, error,
                                             error_len);
  if (status != PROTON_OK) {
    proton_update_stage_release(slot, 1);
    return status;
  }
  proton_update_version_t committed_version = {{0}};
  if (!proton_update_read_version(appimage_path, &committed_version)) {
    close(lock_fd);
    proton_update_set_message(error, error_len,
                              "failed to re-read the current version");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  if (proton_update_compare_versions(target_version, committed_version) < 0) {
    close(lock_fd);
    proton_update_set_message(
        error, error_len,
        "the staged update version is older than the installed application");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_UPDATE_ROLLBACK;
  }
  if (proton_update_compare_versions(target_version, committed_version) == 0) {
    close(lock_fd);
    if (out_outcome != NULL) {
      *out_outcome = PROTON_UPDATE_ALREADY_INSTALLED;
    }
    proton_update_stage_release(slot, 1);
    return PROTON_OK;
  }
  /* Close the staging fd before rename. */
  close(slot->fd);
  slot->fd = -1;
  /* Move the staging file to a visible name beside the AppImage. */
  (void)unlink(staging_path);
  if (rename(slot->staging, staging_path) != 0) {
    proton_update_set_message(error, error_len,
                              "failed to move the staging file into place");
    close(lock_fd);
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  /* Make the new file executable. */
  if (chmod(staging_path, 0755) != 0) {
    (void)unlink(staging_path);
    close(lock_fd);
    proton_update_set_message(error, error_len,
                              "failed to set permissions on the new AppImage");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  /* Move the old AppImage aside. */
  (void)unlink(previous_path);
  if (rename(appimage_path, previous_path) != 0) {
    (void)unlink(staging_path);
    close(lock_fd);
    proton_update_set_message(error, error_len,
                              "failed to move the old AppImage aside");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  /* Move the new file into place. */
  if (rename(staging_path, appimage_path) != 0) {
    /* Attempt to restore the old AppImage. */
    (void)rename(previous_path, appimage_path);
    (void)unlink(staging_path);
    close(lock_fd);
    proton_update_set_message(error, error_len,
                              "failed to move the new AppImage into place");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  if (!proton_update_write_version_sidecar(appimage_path, target_version)) {
    if (rename(appimage_path, staging_path) != 0) {
      proton_update_set_message(
          error, error_len,
          "the update was installed but its version could not be recorded; "
          "the previous AppImage remains beside it");
    } else if (rename(previous_path, appimage_path) != 0) {
      (void)rename(staging_path, appimage_path);
      proton_update_set_message(
          error, error_len,
          "the update version could not be recorded and the previous "
          "AppImage could not be restored");
    } else {
      (void)unlink(staging_path);
      proton_update_set_message(error, error_len,
                                "failed to record the installed version");
    }
    close(lock_fd);
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  /* Record the current path for relaunch and the previous path for cleanup. */
  snprintf(proton_update_previous, sizeof(proton_update_previous), "%s",
           previous_path);
  /* Keep the old AppImage until the replacement completes startup. */
  proton_update_installed_version = target_version;
  close(lock_fd);
  proton_update_stage_release(slot, 1);
  if (out_outcome != NULL) {
    *out_outcome = PROTON_UPDATE_INSTALLED;
  }
  return PROTON_OK;
}

int32_t proton_update_stage_install(
    proton_update_stage_id_t stage, char *error, int32_t error_len) {
  int32_t outcome = PROTON_UPDATE_INSTALLED;
  return proton_update_stage_install_outcome(stage, &outcome, error, error_len);
}

int32_t proton_update_current_version(
    char *out_text, int32_t out_len, char *error, int32_t error_len) {
  proton_update_version_t version = {{0}};
  if (out_text == NULL || out_len < 33) {
    proton_update_set_message(error, error_len, "an application version buffer of at least 33 bytes is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  char appimage_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_appimage(appimage_path,
                                      sizeof(appimage_path))) {
    proton_update_set_message(error, error_len, "the installed application path cannot be resolved");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (!proton_update_read_version(appimage_path, &version)) {
    proton_update_set_message(error, error_len, "the installed application version cannot be read");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (proton_update_compare_versions(proton_update_installed_version, version) > 0) {
    version = proton_update_installed_version;
  }
  proton_update_format_version(version, out_text, (size_t)out_len);
  return PROTON_OK;
}

int32_t proton_update_cleanup_previous(char *error,
                                                  int32_t error_len) {
  char appimage_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_appimage(appimage_path,
                                      sizeof(appimage_path))) {
    return PROTON_OK;
  }
  char previous_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_append_path(appimage_path, ".proton-previous",
                                 previous_path, sizeof(previous_path))) {
    proton_update_set_message(error, error_len,
                              "the previous AppImage path is too long");
    return PROTON_ERR_PLATFORM;
  }
  int lock_fd = -1;
  int32_t status = proton_update_acquire_commit_lock(
      appimage_path, &lock_fd, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  if (unlink(previous_path) != 0 && errno != ENOENT) {
    close(lock_fd);
    proton_update_set_message(error, error_len,
                              "failed to remove the previous AppImage");
    return PROTON_ERR_PLATFORM;
  }
  close(lock_fd);
  proton_update_previous[0] = '\0';
  return PROTON_OK;
}

int32_t proton_update_stage_abort(
    proton_update_stage_id_t stage, char *error, int32_t error_len) {
  proton_update_stage_slot_t *slot = NULL;
  int32_t status =
      proton_update_get_stage(stage, &slot, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  proton_update_stage_release(slot, 1);
  return PROTON_OK;
}

int32_t proton_update_install(const char *archive,
                                         int32_t archive_len,
                                         const char *parent_dir, const char *target_version, char *error,
                                         int32_t error_len) {
  if (archive == NULL || archive_len <= 0) {
    proton_update_set_message(error, error_len, "the update archive is empty");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  proton_update_stage_id_t stage = PROTON_INVALID_HANDLE;
  int32_t status = proton_update_stage_begin_version(
      parent_dir, (int64_t)archive_len, target_version, &stage, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  status = proton_update_stage_write(stage, archive, archive_len, error,
                                     error_len);
  if (status != PROTON_OK) {
    (void)proton_update_stage_abort(stage, error, error_len);
    return status;
  }
  int32_t outcome = PROTON_UPDATE_INSTALLED;
  return proton_update_stage_install_outcome(stage, &outcome, error,
                                             error_len);
}

int32_t proton_update_relaunch(char *error, int32_t error_len) {
  char current[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_appimage(current, sizeof(current))) {
    proton_update_set_message(error, error_len, "the APPIMAGE path is not set");
    return PROTON_ERR_PLATFORM;
  }
  pid_t pid = 0;
  char *argv[] = {current, NULL};
  if (posix_spawn(&pid, current, NULL, NULL, argv, environ) != 0) {
    proton_update_set_message(error, error_len,
                              "failed to relaunch the application");
    return PROTON_ERR_PLATFORM;
  }
  return PROTON_OK;
}

#elif defined(_WIN32)

/* Windows apply path.

   The authenticated artifact is the NSIS installer, not the application
   executable. Installation therefore has two phases: install() keeps the
   verified installer open in a private per-user staging file, then restart()
   elevates and runs it silently. The generated installer terminates the exact
   application process tree, replaces the complete install directory, and
   launches the replacement. */

#define PROTON_UPDATE_MAX_STAGES 8
typedef struct {
  uint32_t generation;
  int occupied;
  int destroyed;
  DWORD owner_thread;
  HANDLE h_file;
  int64_t expected_size;
  int64_t written_size;
  proton_update_version_t target_version;
  wchar_t staging[PROTON_UPDATE_MAX_PATH];
} proton_update_stage_slot_t;

static proton_update_stage_slot_t
    g_update_stages[PROTON_UPDATE_MAX_STAGES];
static CRITICAL_SECTION g_update_stage_mutex;
static INIT_ONCE g_update_stage_mutex_once = INIT_ONCE_STATIC_INIT;
static HANDLE proton_update_pending_installer = INVALID_HANDLE_VALUE;
static HANDLE proton_update_commit_mutex = NULL;
static wchar_t proton_update_pending_installer_path[PROTON_UPDATE_MAX_PATH];
static proton_update_version_t proton_update_pending_version = {{0}};
static int proton_update_pending_cleanup_registered = 0;

static void proton_update_discard_pending(void) {
  if (proton_update_pending_installer != INVALID_HANDLE_VALUE) {
    CloseHandle(proton_update_pending_installer);
    proton_update_pending_installer = INVALID_HANDLE_VALUE;
  }
  if (proton_update_pending_installer_path[0] != L'\0') {
    (void)DeleteFileW(proton_update_pending_installer_path);
    proton_update_pending_installer_path[0] = L'\0';
  }
  proton_update_pending_version = (proton_update_version_t){{0}};
  if (proton_update_commit_mutex != NULL) {
    (void)ReleaseMutex(proton_update_commit_mutex);
    CloseHandle(proton_update_commit_mutex);
    proton_update_commit_mutex = NULL;
  }
}

void proton_update_discard_pending_for_testing(void) {
  proton_update_discard_pending();
}

static BOOL CALLBACK proton_update_initialize_mutex(PINIT_ONCE once,
                                                    PVOID parameter,
                                                    PVOID *context) {
  (void)once;
  (void)parameter;
  (void)context;
  InitializeCriticalSection(&g_update_stage_mutex);
  return TRUE;
}

static void proton_update_ensure_mutex(void) {
  (void)InitOnceExecuteOnce(&g_update_stage_mutex_once,
                            proton_update_initialize_mutex, NULL, NULL);
}

static proton_update_stage_id_t proton_update_make_stage_handle(
    uint32_t generation, uint32_t index) {
  uint64_t raw =
      proton_make_handle(PROTON_HANDLE_TYPE_UPDATE_STAGE, generation, index);
  return (proton_update_stage_id_t)raw;
}

static void proton_update_stage_release(proton_update_stage_slot_t *slot,
                                        int remove_staging) {
  if (slot->h_file != INVALID_HANDLE_VALUE) {
    CloseHandle(slot->h_file);
    slot->h_file = INVALID_HANDLE_VALUE;
  }
  if (remove_staging && slot->staging[0] != L'\0') {
    (void)DeleteFileW(slot->staging);
  }
  proton_update_ensure_mutex();
  EnterCriticalSection(&g_update_stage_mutex);
  slot->staging[0] = L'\0';
  slot->occupied = 0;
  slot->destroyed = 1;
  slot->expected_size = 0;
  slot->written_size = 0;
  slot->target_version = (proton_update_version_t){{0}};
  LeaveCriticalSection(&g_update_stage_mutex);
}

static int32_t proton_update_get_stage(proton_update_stage_id_t handle,
                                       proton_update_stage_slot_t **out_slot,
                                       char *error, int32_t error_len) {
  uint64_t raw = (uint64_t)handle;
  proton_update_ensure_mutex();
  EnterCriticalSection(&g_update_stage_mutex);
  if (handle == PROTON_INVALID_HANDLE ||
      proton_handle_type(raw) != PROTON_HANDLE_TYPE_UPDATE_STAGE) {
    LeaveCriticalSection(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage handle is invalid");
    return PROTON_ERR_INVALID_HANDLE;
  }
  uint32_t index = proton_handle_index(raw);
  uint32_t generation = proton_handle_generation(raw);
  if (index >= PROTON_UPDATE_MAX_STAGES) {
    LeaveCriticalSection(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage handle is out of range");
    return PROTON_ERR_INVALID_HANDLE;
  }
  proton_update_stage_slot_t *slot = &g_update_stages[index];
  if (!slot->occupied || slot->generation != generation) {
    LeaveCriticalSection(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage handle is stale");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (slot->destroyed) {
    LeaveCriticalSection(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage has been aborted");
    return PROTON_ERR_DESTROYED;
  }
  if (slot->owner_thread != GetCurrentThreadId()) {
    LeaveCriticalSection(&g_update_stage_mutex);
    proton_update_set_message(
        error, error_len,
        "the update stage is owned by a different thread");
    return PROTON_ERR_WRONG_THREAD;
  }
  LeaveCriticalSection(&g_update_stage_mutex);
  *out_slot = slot;
  return PROTON_OK;
}

/* Converts a UTF-8 string to a wide string. The caller must free the result. */
static wchar_t *proton_update_utf8_to_wide(const char *utf8) {
  if (utf8 == NULL) {
    return NULL;
  }
  int len = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, NULL, 0);
  if (len <= 0) {
    return NULL;
  }
  wchar_t *wide = (wchar_t *)malloc((size_t)len * sizeof(wchar_t));
  if (wide == NULL) {
    return NULL;
  }
  MultiByteToWideChar(CP_UTF8, 0, utf8, -1, wide, len);
  return wide;
}

/* Returns the running executable path. */
static int proton_update_running_exe(wchar_t *out, size_t out_len) {
  if (proton_update_override[0] != '\0') {
    wchar_t *wide = proton_update_utf8_to_wide(proton_update_override);
    if (wide == NULL) {
      return 0;
    }
    wcsncpy(out, wide, out_len);
    out[out_len - 1] = L'\0';
    free(wide);
    return 1;
  }
  DWORD len = GetModuleFileNameW(NULL, out, (DWORD)out_len);
  if (len == 0 || len >= (DWORD)out_len) {
    return 0;
  }
  return 1;
}

/* Returns the parent directory of a wide path. */
static int proton_update_parent_path_w(const wchar_t *path, wchar_t *out,
                                       size_t out_len) {
  const wchar_t *slash = wcsrchr(path, L'\\');
  if (slash == NULL) {
    slash = wcsrchr(path, L'/');
  }
  if (slash == NULL) {
    return 0;
  }
  size_t length = (size_t)(slash - path);
  if (length >= out_len) {
    return 0;
  }
  wcsncpy(out, path, length);
  out[length] = L'\0';
  return 1;
}

/* Builds the packaged version path beside an executable. */
static void proton_update_version_path_w(const wchar_t *exe_path,
                                          wchar_t *out, size_t out_len) {
  wchar_t parent[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_parent_path_w(exe_path, parent,
                                   PROTON_UPDATE_MAX_PATH)) {
    out[0] = L'\0';
    return;
  }
  int written = _snwprintf(out, out_len, L"%s\\proton-update-version",
                           parent);
  if (written < 0 || (size_t)written >= out_len) {
    out[0] = L'\0';
  }
}

/* Reads the version packaged beside the installed executable. */
static int proton_update_read_version_w(const wchar_t *exe_path,
                                         proton_update_version_t *out_version) {
  wchar_t version_path[PROTON_UPDATE_MAX_PATH];
  proton_update_version_path_w(exe_path, version_path,
                                PROTON_UPDATE_MAX_PATH);
  if (version_path[0] == L'\0') {
    return 0;
  }
  HANDLE h_file = CreateFileW(version_path, GENERIC_READ, FILE_SHARE_READ,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
  if (h_file == INVALID_HANDLE_VALUE) {
    return 0;
  }
  char buffer[64];
  DWORD bytes_read = 0;
  BOOL ok = ReadFile(h_file, buffer, sizeof(buffer) - 1, &bytes_read, NULL);
  CloseHandle(h_file);
  if (!ok || bytes_read == 0) {
    return 0;
  }
  buffer[bytes_read] = '\0';
  if (buffer[bytes_read - 1] == '\n') {
    buffer[--bytes_read] = '\0';
  }
  return proton_update_parse_version(buffer, out_version);
}

static int proton_update_is_installed_w(const wchar_t *exe_path) {
  wchar_t parent[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_parent_path_w(exe_path, parent,
                                   PROTON_UPDATE_MAX_PATH)) {
    return 0;
  }
  wchar_t uninstaller[PROTON_UPDATE_MAX_PATH];
  int written = _snwprintf(uninstaller, PROTON_UPDATE_MAX_PATH,
                           L"%s\\Uninstall.exe", parent);
  if (written < 0 || written >= PROTON_UPDATE_MAX_PATH) {
    return 0;
  }
  DWORD attributes = GetFileAttributesW(uninstaller);
  return attributes != INVALID_FILE_ATTRIBUTES &&
         (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static uint64_t proton_update_path_hash_w(const wchar_t *path) {
  uint64_t hash = 1469598103934665603ULL;
  for (const wchar_t *cursor = path; *cursor != L'\0'; cursor++) {
    hash ^= (uint64_t)*cursor;
    hash *= 1099511628211ULL;
  }
  return hash;
}

static int32_t proton_update_acquire_commit_mutex_w(
    const wchar_t *exe_path, HANDLE *out_mutex, char *error,
    int32_t error_len) {
  wchar_t name[96];
  _snwprintf(name, sizeof(name) / sizeof(name[0]),
             L"Local\\ProtonUpdate-%016llx",
             (unsigned long long)proton_update_path_hash_w(exe_path));
  HANDLE mutex = CreateMutexW(NULL, FALSE, name);
  if (mutex == NULL) {
    proton_update_set_message(error, error_len,
                              "failed to create the update commit mutex");
    return PROTON_ERR_PLATFORM;
  }
  DWORD wait = WaitForSingleObject(mutex, 0);
  if (wait != WAIT_OBJECT_0 && wait != WAIT_ABANDONED) {
    CloseHandle(mutex);
    proton_update_set_message(error, error_len,
                              "another process is installing an update");
    return PROTON_ERR_UPDATE_BUSY;
  }
  *out_mutex = mutex;
  return PROTON_OK;
}

int32_t proton_update_stage_begin_version(
    const char *parent_dir, int64_t expected_size, const char *target_version_text,
    proton_update_stage_id_t *out_stage, char *error, int32_t error_len) {
  proton_update_version_t target_version;
  if (!proton_update_parse_version(target_version_text, &target_version)) {
    proton_update_set_message(error, error_len, "the target version must be major.minor.patch");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (out_stage != NULL) {
    *out_stage = PROTON_INVALID_HANDLE;
  }
  int32_t medium_status = proton_update_require_owned_medium(error, error_len);
  if (medium_status != PROTON_OK) {
    return medium_status;
  }
  if (parent_dir != NULL && parent_dir[0] != '\0') {
    size_t parent_len = strlen(parent_dir);
    /* Accept drive-letter (C:\) or UNC (\\) absolute paths. */
    if (!((parent_len >= 2 && parent_dir[0] == '\\' &&
           parent_dir[1] == '\\') ||
          (parent_len >= 3 &&
           (parent_dir[0] >= 'A' && parent_dir[0] <= 'Z') &&
           parent_dir[1] == ':' &&
           (parent_dir[2] == '\\' || parent_dir[2] == '/')) ||
          (parent_len >= 3 &&
           (parent_dir[0] >= 'a' && parent_dir[0] <= 'z') &&
           parent_dir[1] == ':' &&
           (parent_dir[2] == '\\' || parent_dir[2] == '/')))) {
      proton_update_set_message(error, error_len,
                                "the staging parent directory must be absolute");
      return PROTON_ERR_INVALID_ARGUMENT;
    }
  }
  wchar_t exe_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_exe(exe_path, PROTON_UPDATE_MAX_PATH)) {
    proton_update_set_message(error, error_len,
                              "failed to determine the running executable path");
    return PROTON_ERR_PLATFORM;
  }
  if (!proton_update_is_installed_w(exe_path)) {
    proton_update_set_message(
        error, error_len,
        "self-update is only available for NSIS installations on Windows");
    return PROTON_ERR_UNSUPPORTED;
  }
  wchar_t stage_dir[PROTON_UPDATE_MAX_PATH];
  if (parent_dir != NULL && parent_dir[0] != '\0') {
    wchar_t *wide_parent = proton_update_utf8_to_wide(parent_dir);
    if (wide_parent == NULL) {
      proton_update_set_message(error, error_len,
                                "failed to convert the parent directory path");
      return PROTON_ERR_INVALID_ARGUMENT;
    }
    wcsncpy(stage_dir, wide_parent, PROTON_UPDATE_MAX_PATH);
    stage_dir[PROTON_UPDATE_MAX_PATH - 1] = L'\0';
    free(wide_parent);
  } else {
    DWORD length = GetTempPathW(PROTON_UPDATE_MAX_PATH, stage_dir);
    if (length == 0 || length >= PROTON_UPDATE_MAX_PATH) {
      proton_update_set_message(error, error_len,
                                "failed to determine the update staging directory");
      return PROTON_ERR_PLATFORM;
    }
  }
  proton_update_ensure_mutex();
  EnterCriticalSection(&g_update_stage_mutex);
  uint32_t index = 0;
  int found = 0;
  for (uint32_t i = 0; i < PROTON_UPDATE_MAX_STAGES; i++) {
    if (!g_update_stages[i].occupied) {
      index = i;
      found = 1;
      break;
    }
  }
  if (!found) {
    LeaveCriticalSection(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "too many concurrent update stages");
    return PROTON_ERR_UPDATE_BUSY;
  }
  proton_update_stage_slot_t *slot = &g_update_stages[index];
  uint32_t generation = proton_next_handle_generation(slot->generation);
  memset(slot, 0, sizeof(*slot));
  slot->generation = generation;
  slot->occupied = 1;
  slot->destroyed = 0;
  slot->owner_thread = GetCurrentThreadId();
  slot->h_file = INVALID_HANDLE_VALUE;
  slot->expected_size = expected_size;
  slot->written_size = 0;
  slot->target_version = target_version;
  LeaveCriticalSection(&g_update_stage_mutex);
  /* CREATE_NEW makes the name reservation and file creation one operation. */
  for (uint32_t attempt = 0; attempt < 32; attempt++) {
    _snwprintf(slot->staging, PROTON_UPDATE_MAX_PATH,
               L"%s\\proton-update-%lu-%llu-%u-%u.exe", stage_dir,
               (unsigned long)GetCurrentProcessId(),
               (unsigned long long)GetTickCount64(), generation,
               index + attempt);
    slot->staging[PROTON_UPDATE_MAX_PATH - 1] = L'\0';
    slot->h_file = CreateFileW(
        slot->staging, GENERIC_WRITE, 0, NULL, CREATE_NEW,
        FILE_ATTRIBUTE_TEMPORARY, NULL);
    if (slot->h_file != INVALID_HANDLE_VALUE ||
        GetLastError() != ERROR_FILE_EXISTS) {
      break;
    }
  }
  if (slot->h_file == INVALID_HANDLE_VALUE) {
    proton_update_set_message(error, error_len,
                              "failed to create a staging file");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  if (out_stage != NULL) {
    *out_stage = proton_update_make_stage_handle(generation, index);
  }
  return PROTON_OK;
}

int32_t proton_update_stage_write(
    proton_update_stage_id_t stage, const char *chunk, int32_t chunk_len,
    char *error, int32_t error_len) {
  proton_update_stage_slot_t *slot = NULL;
  int32_t status =
      proton_update_get_stage(stage, &slot, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  if (chunk == NULL || chunk_len < 0) {
    proton_update_set_message(error, error_len, "invalid chunk");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (slot->expected_size > 0 &&
      slot->written_size + (int64_t)chunk_len > slot->expected_size) {
    proton_update_set_message(error, error_len,
                              "the update stage overflowed its expected size");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  DWORD bytes_written = 0;
  if (!WriteFile(slot->h_file, chunk, (DWORD)chunk_len, &bytes_written,
                 NULL) ||
      bytes_written != (DWORD)chunk_len) {
    proton_update_set_message(error, error_len,
                              "failed to write to the staging file");
    return PROTON_ERR_PLATFORM;
  }
  slot->written_size += (int64_t)chunk_len;
  return PROTON_OK;
}

int32_t proton_update_stage_install_outcome(
    proton_update_stage_id_t stage, int32_t *out_outcome, char *error,
    int32_t error_len) {
  if (out_outcome != NULL) {
    *out_outcome = PROTON_UPDATE_INSTALLED;
  }
  proton_update_stage_slot_t *slot = NULL;
  int32_t status =
      proton_update_get_stage(stage, &slot, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  if (slot->expected_size > 0 && slot->written_size != slot->expected_size) {
    proton_update_set_message(
        error, error_len,
        "the update stage is incomplete; expected and written sizes differ");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  wchar_t exe_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_exe(exe_path, PROTON_UPDATE_MAX_PATH)) {
    proton_update_set_message(error, error_len,
                              "failed to determine the running executable path");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  /* Flush the staging file. */
  if (!FlushFileBuffers(slot->h_file)) {
    proton_update_set_message(error, error_len,
                              "failed to flush the staging file");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  CloseHandle(slot->h_file);
  slot->h_file = INVALID_HANDLE_VALUE;
  /* Read the current version. */
  proton_update_version_t current_version = {{0}};
  if (!proton_update_read_version_w(exe_path, &current_version)) {
    proton_update_set_message(error, error_len,
                              "failed to read the current version");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  proton_update_version_t target_version = slot->target_version;
  if (proton_update_compare_versions(target_version, current_version) < 0) {
    proton_update_set_message(
        error, error_len,
        "the staged update version is older than the installed application");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_UPDATE_ROLLBACK;
  }
  if (proton_update_compare_versions(target_version, current_version) == 0) {
    if (out_outcome != NULL) {
      *out_outcome = PROTON_UPDATE_ALREADY_INSTALLED;
    }
    proton_update_stage_release(slot, 1);
    return PROTON_OK;
  }
  if (proton_update_pending_installer != INVALID_HANDLE_VALUE) {
    proton_update_set_message(error, error_len,
                              "an update is already ready to install");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_UPDATE_BUSY;
  }
  HANDLE commit_mutex = NULL;
  status = proton_update_acquire_commit_mutex_w(
      exe_path, &commit_mutex, error, error_len);
  if (status != PROTON_OK) {
    proton_update_stage_release(slot, 1);
    return status;
  }
  proton_update_version_t committed_version = {{0}};
  if (!proton_update_read_version_w(exe_path, &committed_version)) {
    ReleaseMutex(commit_mutex);
    CloseHandle(commit_mutex);
    proton_update_set_message(error, error_len,
                              "failed to re-read the current version");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  if (proton_update_compare_versions(target_version, committed_version) < 0) {
    ReleaseMutex(commit_mutex);
    CloseHandle(commit_mutex);
    proton_update_set_message(
        error, error_len,
        "the staged update version is older than the installed application");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_UPDATE_ROLLBACK;
  }
  if (proton_update_compare_versions(target_version, committed_version) == 0) {
    ReleaseMutex(commit_mutex);
    CloseHandle(commit_mutex);
    if (out_outcome != NULL) {
      *out_outcome = PROTON_UPDATE_ALREADY_INSTALLED;
    }
    proton_update_stage_release(slot, 1);
    return PROTON_OK;
  }
  HANDLE installer = CreateFileW(slot->staging, GENERIC_READ, FILE_SHARE_READ,
                                 NULL, OPEN_EXISTING,
                                 FILE_ATTRIBUTE_NORMAL, NULL);
  if (installer == INVALID_HANDLE_VALUE) {
    ReleaseMutex(commit_mutex);
    CloseHandle(commit_mutex);
    proton_update_set_message(error, error_len,
                              "failed to lock the verified update installer");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  /* The verified installer stays open until ShellExecute accepts it. Moving
     ownership out of the stage prevents any path-based verification/use gap. */
  proton_update_pending_installer = installer;
  wcsncpy(proton_update_pending_installer_path, slot->staging,
          PROTON_UPDATE_MAX_PATH);
  proton_update_pending_installer_path[PROTON_UPDATE_MAX_PATH - 1] = L'\0';
  slot->staging[0] = L'\0';
  proton_update_pending_version = target_version;
  proton_update_commit_mutex = commit_mutex;
  if (!proton_update_pending_cleanup_registered) {
    (void)atexit(proton_update_discard_pending);
    proton_update_pending_cleanup_registered = 1;
  }
  proton_update_stage_release(slot, 0);
  if (out_outcome != NULL) {
    *out_outcome = PROTON_UPDATE_INSTALLED;
  }
  return PROTON_OK;
}

int32_t proton_update_stage_install(
    proton_update_stage_id_t stage, char *error, int32_t error_len) {
  int32_t outcome = PROTON_UPDATE_INSTALLED;
  return proton_update_stage_install_outcome(stage, &outcome, error, error_len);
}

int32_t proton_update_current_version(
    char *out_text, int32_t out_len, char *error, int32_t error_len) {
  proton_update_version_t version = {{0}};
  if (out_text == NULL || out_len < 33) {
    proton_update_set_message(error, error_len, "an application version buffer of at least 33 bytes is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  wchar_t exe_path[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_exe(exe_path, PROTON_UPDATE_MAX_PATH)) {
    proton_update_set_message(error, error_len, "the installed application path cannot be resolved");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (!proton_update_read_version_w(exe_path, &version)) {
    proton_update_set_message(error, error_len, "the installed application version cannot be read");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (proton_update_compare_versions(proton_update_pending_version, version) > 0) {
    version = proton_update_pending_version;
  }
  proton_update_format_version(version, out_text, (size_t)out_len);
  return PROTON_OK;
}

int32_t proton_update_cleanup_previous(char *error,
                                                  int32_t error_len) {
  (void)error;
  (void)error_len;
  return PROTON_OK;
}

int32_t proton_update_stage_abort(
    proton_update_stage_id_t stage, char *error, int32_t error_len) {
  proton_update_stage_slot_t *slot = NULL;
  int32_t status =
      proton_update_get_stage(stage, &slot, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  proton_update_stage_release(slot, 1);
  return PROTON_OK;
}

int32_t proton_update_install(const char *archive,
                                         int32_t archive_len,
                                         const char *parent_dir, const char *target_version, char *error,
                                         int32_t error_len) {
  if (archive == NULL || archive_len <= 0) {
    proton_update_set_message(error, error_len, "the update archive is empty");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  proton_update_stage_id_t stage = PROTON_INVALID_HANDLE;
  int32_t status = proton_update_stage_begin_version(
      parent_dir, (int64_t)archive_len, target_version, &stage, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  status = proton_update_stage_write(stage, archive, archive_len, error,
                                     error_len);
  if (status != PROTON_OK) {
    (void)proton_update_stage_abort(stage, error, error_len);
    return status;
  }
  int32_t outcome = PROTON_UPDATE_INSTALLED;
  return proton_update_stage_install_outcome(stage, &outcome, error,
                                             error_len);
}

static HANDLE proton_update_instance_lock = NULL;

int32_t proton_update_set_instance_lock(int64_t handle) {
  if (proton_update_pending_installer == INVALID_HANDLE_VALUE) return 0;
  proton_update_instance_lock = (HANDLE)(intptr_t)handle;
  return 1;
}

int32_t proton_update_relaunch(char *error, int32_t error_len) {
  HANDLE instance_lock = proton_update_instance_lock;
  proton_update_instance_lock = NULL;
  wchar_t exe_path[PROTON_UPDATE_MAX_PATH];
  wchar_t install_dir[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_exe(exe_path, PROTON_UPDATE_MAX_PATH) ||
      !proton_update_parent_path_w(exe_path, install_dir,
                                   PROTON_UPDATE_MAX_PATH)) {
    proton_update_set_message(error, error_len,
                              "failed to determine the update installation directory");
    proton_update_discard_pending();
    return PROTON_ERR_PLATFORM;
  }
  if (proton_update_pending_installer == INVALID_HANDLE_VALUE) {
    /* Another process may already have installed the authenticated version. */
    SHELLEXECUTEINFOW launch;
    ZeroMemory(&launch, sizeof(launch));
    launch.cbSize = sizeof(launch);
    launch.fMask = SEE_MASK_NOASYNC;
    launch.lpVerb = L"open";
    launch.lpFile = exe_path;
    launch.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&launch)) {
      proton_update_set_message(error, error_len, "failed to start the installed application");
      return PROTON_ERR_PLATFORM;
    }
    return PROTON_OK;
  }
  FILETIME created, exited, kernel, user;
  if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
    proton_update_set_message(error, error_len, "failed to identify the updating process");
    proton_update_discard_pending();
    return PROTON_ERR_PLATFORM;
  }
  ULARGE_INTEGER identity;
  identity.LowPart = created.dwLowDateTime;
  identity.HighPart = created.dwHighDateTime;
  /* NSIS requires /D last and unquoted, including paths containing spaces.
     Both-mode installers also use this directory to recover the install scope. */
  HANDLE ready = NULL;
  if (instance_lock != NULL) {
    ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (ready == NULL) {
      proton_update_set_message(error, error_len, "failed to create the installer handoff event");
      proton_update_discard_pending();
      return PROTON_ERR_PLATFORM;
    }
  }
  wchar_t parameters[PROTON_UPDATE_MAX_PATH + 256];
  int written = _snwprintf(parameters, sizeof(parameters) / sizeof(parameters[0]),
                           L"/S /PROTON-UPDATE=1 /PROTON-PID=%lu /PROTON-CREATED=%llu /PROTON-LOCK=%llu /PROTON-READY=%llu /D=%ls",
                           (unsigned long)GetCurrentProcessId(),
                           (unsigned long long)identity.QuadPart,
                           (unsigned long long)(uintptr_t)instance_lock,
                           (unsigned long long)(uintptr_t)ready, install_dir);
  if (written < 0 || (size_t)written >= sizeof(parameters) / sizeof(parameters[0])) {
    proton_update_set_message(error, error_len,
                              "the update installer arguments are too long");
    if (ready != NULL) CloseHandle(ready);
    proton_update_discard_pending();
    return PROTON_ERR_PLATFORM;
  }
  SHELLEXECUTEINFOW execute;
  ZeroMemory(&execute, sizeof(execute));
  execute.cbSize = sizeof(execute);
  execute.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
  /* Let the installer's manifest request elevation for its install mode. */
  execute.lpVerb = L"open";
  execute.lpFile = proton_update_pending_installer_path;
  execute.lpParameters = parameters;
  execute.nShow = SW_HIDE;
  if (!ShellExecuteExW(&execute)) {
    proton_update_set_message(error, error_len,
                              "failed to start the Windows update installer");
    if (ready != NULL) CloseHandle(ready);
    proton_update_discard_pending();
    return PROTON_ERR_PLATFORM;
  }
  if (ready != NULL) {
    HANDLE waits[] = {ready, execute.hProcess};
    DWORD count = execute.hProcess != NULL ? 2 : 1;
    DWORD result = WaitForMultipleObjects(count, waits, FALSE, 60000);
    CloseHandle(ready);
    if (result != WAIT_OBJECT_0) {
      if (execute.hProcess != NULL) {
        TerminateProcess(execute.hProcess, 1);
        CloseHandle(execute.hProcess);
      }
      proton_update_set_message(error, error_len,
          result == WAIT_TIMEOUT
              ? "installer instance handoff timed out after 60000 ms"
              : "the installer exited or the wait failed before accepting instance ownership");
      proton_update_discard_pending();
      return PROTON_ERR_PLATFORM;
    }
  }
  if (execute.hProcess != NULL) {
    CloseHandle(execute.hProcess);
  }
  CloseHandle(proton_update_pending_installer);
  proton_update_pending_installer = INVALID_HANDLE_VALUE;
  proton_update_pending_installer_path[0] = L'\0';
  /* The installer now keeps the application identity reserved while waiting
     for this process and replacing the installation. */
  return PROTON_OK;
}

#else

/* Installation can remove or rename the running executable. Retain the
   authenticated installation destination instead of resolving that old file
   again when launching the replacement. */
static char proton_update_relaunch_bundle[PROTON_UPDATE_MAX_PATH];

/* Returns the `.app` directory containing the running executable.

   A macOS bundle puts the executable at `<name>.app/Contents/MacOS/<exe>`, so
   the bundle is three components up. An executable that is not in that layout
   has no bundle to replace, and saying so is better than guessing at one. */
static int proton_update_running_bundle(char *out, size_t out_len) {
  if (proton_update_override[0] != '\0') {
    snprintf(out, out_len, "%s", proton_update_override);
    return 1;
  }
  char executable[PROTON_UPDATE_MAX_PATH];
  uint32_t size = (uint32_t)sizeof(executable);
  if (_NSGetExecutablePath(executable, &size) != 0) {
    return 0;
  }
  char resolved[PROTON_UPDATE_MAX_PATH];
  if (realpath(executable, resolved) == NULL) {
    return 0;
  }
  for (int level = 0; level < 3; level++) {
    char *slash = strrchr(resolved, '/');
    if (slash == NULL || slash == resolved) {
      return 0;
    }
    *slash = '\0';
  }
  size_t length = strlen(resolved);
  if (length < 4 || strcmp(resolved + length - 4, ".app") != 0) {
    return 0;
  }
  snprintf(out, out_len, "%s", resolved);
  return 1;
}

static int proton_update_parent_path(const char *path, char *out,
                                     size_t out_len) {
  const char *slash = strrchr(path, '/');
  if (slash == NULL) {
    return 0;
  }
  size_t length = slash == path ? 1 : (size_t)(slash - path);
  if (length >= out_len) {
    return 0;
  }
  memcpy(out, path, length);
  out[length] = '\0';
  return 1;
}

static int proton_update_is_directory(const char *path) {
  struct stat info;
  return lstat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

static int proton_update_has_suffix(const char *value, const char *suffix) {
  size_t value_len = strlen(value);
  size_t suffix_len = strlen(suffix);
  return value_len >= suffix_len &&
         strcmp(value + value_len - suffix_len, suffix) == 0;
}

/* Runs a command to completion and reports whether it succeeded. */
static int proton_update_run(char *const argv[]) {
  pid_t child = 0;
  if (posix_spawn(&child, argv[0], NULL, NULL, argv, environ) != 0) {
    return 0;
  }
  int status = 0;
  pid_t waited;
  do {
    waited = waitpid(child, &status, 0);
  } while (waited < 0 && errno == EINTR);
  if (waited != child) {
    return 0;
  }
  return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

/* Returns the single `.app` directory directly inside a directory.

   Exactly one is required. An archive containing several bundles does not say
   which one to install, and picking the first would make that choice silently.
*/
static int proton_update_find_bundle(const char *directory, char *out,
                                     size_t out_len) {
  DIR *handle = opendir(directory);
  if (handle == NULL) {
    return 0;
  }
  int found = 0;
  struct dirent *entry = NULL;
  while ((entry = readdir(handle)) != NULL) {
    if (entry->d_name[0] == '.') {
      continue;
    }
    if (!proton_update_has_suffix(entry->d_name, ".app")) {
      continue;
    }
    char candidate[PROTON_UPDATE_MAX_PATH];
    int written = snprintf(candidate, sizeof(candidate), "%s/%s", directory,
                           entry->d_name);
    if (written < 0 || (size_t)written >= sizeof(candidate)) {
      continue;
    }
    if (!proton_update_is_directory(candidate)) {
      continue;
    }
    found++;
    if (found > 1) {
      break;
    }
    /* A path that does not fit is not reported as a shorter path that exists:
       truncation here would hand back a directory nobody asked to install. */
    if (strlen(candidate) >= out_len) {
      closedir(handle);
      return 0;
    }
    snprintf(out, out_len, "%s", candidate);
  }
  closedir(handle);
  return found == 1;
}

/* Removes one physical directory tree without following symlinks or crossing
   into another filesystem. Staging paths come directly from mkdtemp; retained
   bundle paths belong to the private per-installation directory and have
   already transitioned to the deleting state before reaching this function. */
static int proton_update_remove_tree(const char *directory) {
  char *paths[] = {(char *)directory, NULL};
  FTS *tree = fts_open(paths, FTS_PHYSICAL | FTS_NOCHDIR | FTS_XDEV, NULL);
  if (tree == NULL) {
    return 0;
  }
  int ok = 1;
  FTSENT *entry = NULL;
  while ((entry = fts_read(tree)) != NULL) {
    switch (entry->fts_info) {
    case FTS_D:
      break;
    case FTS_DP:
      if (rmdir(entry->fts_accpath) != 0) {
        ok = 0;
      }
      break;
    case FTS_F:
    case FTS_SL:
    case FTS_SLNONE:
    case FTS_DEFAULT:
      if (unlink(entry->fts_accpath) != 0) {
        ok = 0;
      }
      break;
    default:
      ok = 0;
      break;
    }
  }
  if (fts_close(tree) != 0) {
    ok = 0;
  }
  return ok;
}

#define PROTON_UPDATE_MAX_STAGES 8
typedef struct {
  uint32_t generation;
  int occupied;
  int destroyed;
  pthread_t owner_thread;
  int fd;
  int64_t expected_size;
  int64_t written_size;
  proton_update_version_t target_version;
  char staging[PROTON_UPDATE_MAX_PATH];
  char archive_path[PROTON_UPDATE_MAX_PATH];
} proton_update_stage_slot_t;

static proton_update_stage_slot_t
    g_update_stages[PROTON_UPDATE_MAX_STAGES];
static pthread_mutex_t g_update_stage_mutex = PTHREAD_MUTEX_INITIALIZER;

static proton_update_stage_id_t proton_update_make_stage_handle(
    uint32_t generation, uint32_t index) {
  uint64_t raw =
      proton_make_handle(PROTON_HANDLE_TYPE_UPDATE_STAGE, generation, index);
  return (proton_update_stage_id_t)raw;
}

static void proton_update_stage_release(proton_update_stage_slot_t *slot,
                                        int remove_staging) {
  if (slot->fd >= 0) {
    (void)close(slot->fd);
    slot->fd = -1;
  }
  if (remove_staging && slot->staging[0] != '\0') {
    (void)proton_update_remove_tree(slot->staging);
  }
  pthread_mutex_lock(&g_update_stage_mutex);
  slot->staging[0] = '\0';
  slot->archive_path[0] = '\0';
  slot->destroyed = 1;
  slot->expected_size = 0;
  slot->written_size = 0;
  slot->target_version = (proton_update_version_t){{0}};
  pthread_mutex_unlock(&g_update_stage_mutex);
}

static int32_t proton_update_get_stage(proton_update_stage_id_t handle,
                                       proton_update_stage_slot_t **out_slot,
                                       char *error, int32_t error_len) {
  uint64_t raw = (uint64_t)handle;
  pthread_mutex_lock(&g_update_stage_mutex);
  if (handle == PROTON_INVALID_HANDLE ||
      proton_handle_type(raw) != PROTON_HANDLE_TYPE_UPDATE_STAGE) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage handle is invalid");
    return PROTON_ERR_INVALID_HANDLE;
  }
  uint32_t index = proton_handle_index(raw);
  uint32_t generation = proton_handle_generation(raw);
  if (index >= PROTON_UPDATE_MAX_STAGES) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage handle is out of range");
    return PROTON_ERR_INVALID_HANDLE;
  }
  proton_update_stage_slot_t *slot = &g_update_stages[index];
  if (!slot->occupied || slot->generation != generation) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage handle is stale");
    return PROTON_ERR_INVALID_HANDLE;
  }
  if (slot->destroyed) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage is already closed");
    return PROTON_ERR_DESTROYED;
  }
  if (pthread_equal(slot->owner_thread, pthread_self()) == 0) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage belongs to another thread");
    return PROTON_ERR_WRONG_THREAD;
  }
  *out_slot = slot;
  pthread_mutex_unlock(&g_update_stage_mutex);
  return PROTON_OK;
}

int32_t proton_update_stage_begin_version(
    const char *parent_dir, int64_t expected_size, const char *target_version_text,
    proton_update_stage_id_t *out_stage, char *error, int32_t error_len) {
  proton_update_version_t target_version;
  if (!proton_update_parse_version(target_version_text, &target_version)) {
    proton_update_set_message(error, error_len, "the target version must be major.minor.patch");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (out_stage != NULL) {
    *out_stage = PROTON_INVALID_HANDLE;
  }
  /* Before anything is downloaded: a managed installation reports why rather
     than staging bytes it could never install. */
  int32_t medium_status = proton_update_require_owned_medium(error, error_len);
  if (medium_status != PROTON_OK) {
    return medium_status;
  }
  if (parent_dir != NULL && parent_dir[0] != '\0' && parent_dir[0] != '/') {
    proton_update_set_message(error, error_len,
                              "the staging parent directory must be absolute");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  char current_bundle[PROTON_UPDATE_MAX_PATH];
  char current_parent[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_bundle(current_bundle, sizeof(current_bundle)) ||
      !proton_update_parent_path(current_bundle, current_parent,
                                 sizeof(current_parent))) {
    proton_update_set_message(
        error, error_len,
        "the running executable is not inside a .app bundle, so a "
        "same-volume update stage cannot be created");
    return PROTON_ERR_PLATFORM;
  }
  if (parent_dir == NULL || parent_dir[0] == '\0') {
    parent_dir = current_parent;
  } else {
    struct stat parent_info;
    struct stat current_parent_info;
    if (stat(parent_dir, &parent_info) != 0 ||
        stat(current_parent, &current_parent_info) != 0) {
      proton_update_set_message(
          error, error_len,
          "the staging parent filesystem could not be inspected");
      return PROTON_ERR_PLATFORM;
    }
    if (parent_info.st_dev != current_parent_info.st_dev) {
      proton_update_set_message(
          error, error_len,
          "the staging parent must be on the running application's filesystem");
      return PROTON_ERR_INVALID_ARGUMENT;
    }
  }
  if (expected_size <= 0) {
    proton_update_set_message(error, error_len,
                              "the expected update size must be positive");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (out_stage == NULL) {
    proton_update_set_message(error, error_len,
                              "an update stage output is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }

  proton_update_stage_slot_t *slot = NULL;
  uint32_t index = 0;
  pthread_mutex_lock(&g_update_stage_mutex);
  for (; index < PROTON_UPDATE_MAX_STAGES; index++) {
    proton_update_stage_slot_t *candidate = &g_update_stages[index];
    if (!candidate->occupied || candidate->destroyed) {
      slot = candidate;
      break;
    }
  }
  if (slot == NULL) {
    pthread_mutex_unlock(&g_update_stage_mutex);
    proton_update_set_message(error, error_len,
                              "the update stage registry is full");
    return PROTON_ERR_ENGINE;
  }
  if (slot->generation == 0) {
    slot->generation = 1;
  } else {
    slot->generation = proton_next_handle_generation(slot->generation);
  }
  slot->occupied = 1;
  slot->destroyed = 0;
  slot->owner_thread = pthread_self();
  slot->fd = -1;
  slot->expected_size = expected_size;
  slot->written_size = 0;
  slot->target_version = target_version;
  slot->staging[0] = '\0';
  slot->archive_path[0] = '\0';
  pthread_mutex_unlock(&g_update_stage_mutex);

  int written = snprintf(slot->staging, sizeof(slot->staging),
                         "%s/.proton-update-XXXXXX", parent_dir);
  if (written < 0 || (size_t)written >= sizeof(slot->staging)) {
    proton_update_stage_release(slot, 0);
    proton_update_set_message(error, error_len,
                              "the staging directory path is too long");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (mkdtemp(slot->staging) == NULL) {
    proton_update_stage_release(slot, 0);
    proton_update_set_message(error, error_len,
                              "the staging directory could not be created");
    return PROTON_ERR_PLATFORM;
  }
  written = snprintf(slot->archive_path, sizeof(slot->archive_path),
                     "%s/update.zip", slot->staging);
  if (written < 0 || (size_t)written >= sizeof(slot->archive_path)) {
    proton_update_stage_release(slot, 1);
    proton_update_set_message(error, error_len,
                              "the staging directory path is too long");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  slot->fd = open(slot->archive_path, O_WRONLY | O_CREAT | O_EXCL,
                  S_IRUSR | S_IWUSR);
  if (slot->fd < 0) {
    proton_update_stage_release(slot, 1);
    proton_update_set_message(error, error_len,
                              "the update archive could not be created");
    return PROTON_ERR_PLATFORM;
  }
  *out_stage = proton_update_make_stage_handle(slot->generation, index);
  return PROTON_OK;
}

int32_t proton_update_stage_write(
    proton_update_stage_id_t stage, const char *chunk, int32_t chunk_len,
    char *error, int32_t error_len) {
  proton_update_stage_slot_t *slot = NULL;
  int32_t status =
      proton_update_get_stage(stage, &slot, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  if (chunk_len < 0 || (chunk_len > 0 && chunk == NULL)) {
    proton_update_set_message(error, error_len,
                              "the update chunk is invalid");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if ((int64_t)chunk_len > slot->expected_size - slot->written_size) {
    proton_update_set_message(error, error_len,
                              "the update exceeds its signed size");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  int32_t written = 0;
  while (written < chunk_len) {
    ssize_t count =
        write(slot->fd, chunk + written, (size_t)(chunk_len - written));
    if (count < 0 && errno == EINTR) {
      continue;
    }
    if (count <= 0) {
      proton_update_set_message(error, error_len,
                                "the update archive could not be written");
      return PROTON_ERR_PLATFORM;
    }
    written += (int32_t)count;
  }
  slot->written_size += chunk_len;
  return PROTON_OK;
}

int32_t proton_update_stage_abort(
    proton_update_stage_id_t stage, char *error, int32_t error_len) {
  proton_update_stage_slot_t *slot = NULL;
  int32_t status =
      proton_update_get_stage(stage, &slot, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  proton_update_stage_release(slot, 1);
  return PROTON_OK;
}

static int32_t proton_update_expand_staged_archive(
    proton_update_stage_slot_t *stage,
    char *bundle_buffer, int32_t bundle_buffer_len, char *error,
    int32_t error_len) {
  if (bundle_buffer != NULL && bundle_buffer_len > 0) {
    bundle_buffer[0] = '\0';
  }
  if (bundle_buffer == NULL || bundle_buffer_len <= 0) {
    proton_update_set_message(error, error_len,
                              "a buffer for the expanded bundle is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }

  /* `ditto` rather than an unzip implementation written here: a macOS bundle
     carries resource forks, symlinks and extended attributes that a plain
     extractor drops, and a bundle that loses them fails its code signature. */
  char *const argv[] = {"/usr/bin/ditto", "-x", "-k", stage->archive_path,
                        stage->staging, NULL};
  if (!proton_update_run(argv)) {
    proton_update_set_message(error, error_len,
                              "the update archive could not be expanded");
    return PROTON_ERR_PLATFORM;
  }
  /* The archive has done its job. Removing it keeps one copy of the
     application on disk rather than two, and leaves the staging directory
     empty once the bundle is moved out of it. */
  (void)unlink(stage->archive_path);

  if (!proton_update_find_bundle(stage->staging, bundle_buffer,
                                 (size_t)bundle_buffer_len)) {
    proton_update_set_message(
        error, error_len,
        "the update archive does not contain exactly one .app bundle");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  return PROTON_OK;
}

/* The longest signing identifier this compares. Bundle identifiers are
   reverse-DNS names and team identifiers are ten characters; anything past
   this is not a name either side of the comparison would produce. */
#define PROTON_UPDATE_MAX_IDENTITY 256

static SecStaticCodeRef proton_update_static_code(const char *path) {
  CFStringRef text =
      CFStringCreateWithCString(NULL, path, kCFStringEncodingUTF8);
  if (text == NULL) {
    return NULL;
  }
  CFURLRef url =
      CFURLCreateWithFileSystemPath(NULL, text, kCFURLPOSIXPathStyle, true);
  CFRelease(text);
  if (url == NULL) {
    return NULL;
  }
  SecStaticCodeRef code = NULL;
  OSStatus status = SecStaticCodeCreateWithPath(url, kSecCSDefaultFlags, &code);
  CFRelease(url);
  if (status != errSecSuccess) {
    return NULL;
  }
  return code;
}

#define PROTON_UPDATE_VERSION_KEY "CFBundleShortVersionString"

/* Reads the application version from its code-signed Info.plist. */
static int proton_update_bundle_version(const char *bundle,
                                         proton_update_version_t *out_version, char *error,
                                         int32_t error_len) {
  char path[PROTON_UPDATE_MAX_PATH];
  int written = snprintf(path, sizeof(path), "%s/Contents/Info.plist", bundle);
  if (written < 0 || (size_t)written >= sizeof(path)) {
    proton_update_set_message(error, error_len,
                              "the application Info.plist path is too long");
    return 0;
  }
  FILE *file = fopen(path, "rb");
  if (file == NULL || fseek(file, 0, SEEK_END) != 0) {
    if (file != NULL) {
      fclose(file);
    }
    proton_update_set_message(error, error_len,
                              "the application Info.plist cannot be read");
    return 0;
  }
  long length = ftell(file);
  if (length <= 0 || length > 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) {
    fclose(file);
    proton_update_set_message(error, error_len,
                              "the application Info.plist has an invalid size");
    return 0;
  }
  UInt8 *bytes = malloc((size_t)length);
  if (bytes == NULL || fread(bytes, 1, (size_t)length, file) != (size_t)length) {
    free(bytes);
    fclose(file);
    proton_update_set_message(error, error_len,
                              "the application Info.plist cannot be read");
    return 0;
  }
  fclose(file);
  CFDataRef data = CFDataCreate(NULL, bytes, (CFIndex)length);
  free(bytes);
  if (data == NULL) {
    proton_update_set_message(error, error_len,
                              "the application Info.plist cannot be decoded");
    return 0;
  }
  CFErrorRef parse_error = NULL;
  CFPropertyListRef property = CFPropertyListCreateWithData(
      NULL, data, kCFPropertyListImmutable, NULL, &parse_error);
  CFRelease(data);
  if (parse_error != NULL) {
    CFRelease(parse_error);
  }
  if (property == NULL || CFGetTypeID(property) != CFDictionaryGetTypeID()) {
    if (property != NULL) {
      CFRelease(property);
    }
    proton_update_set_message(error, error_len,
                              "the application Info.plist is not a dictionary");
    return 0;
  }
  CFTypeRef raw = CFDictionaryGetValue((CFDictionaryRef)property,
                                       CFSTR(PROTON_UPDATE_VERSION_KEY));
  if (raw == NULL || CFGetTypeID(raw) != CFStringGetTypeID()) {
    CFRelease(property);
    proton_update_set_message(
        error, error_len,
        "the application has no valid version");
    return 0;
  }
  char text[64];
  int converted = CFStringGetCString((CFStringRef)raw, text, sizeof(text),
                                     kCFStringEncodingASCII);
  CFRelease(property);
  if (!converted) {
    proton_update_set_message(
        error, error_len,
        "the application has no valid version");
    return 0;
  }
  if (!proton_update_parse_version(text, out_version)) {
    proton_update_set_message(error, error_len,
                              "the application version must be major.minor.patch");
    return 0;
  }
  return 1;
}

int32_t proton_update_current_version(
    char *out_text, int32_t out_len, char *error, int32_t error_len) {
  proton_update_version_t version = {{0}};
  if (out_text == NULL || out_len < 33) {
    proton_update_set_message(error, error_len, "an application version buffer of at least 33 bytes is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  char current[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_bundle(current, sizeof(current))) {
    proton_update_set_message(
        error, error_len,
        "the running executable is not inside a .app bundle, so its update "
        "version cannot be read");
    return PROTON_ERR_UNSUPPORTED;
  }
  if (!proton_update_bundle_version(current, &version, error,
                                     error_len)) {
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  proton_update_format_version(version, out_text, (size_t)out_len);
  return PROTON_OK;
}

/* Acquires the one commit lock shared by every process updating this install.

   Downloads and extraction deliberately happen before this point. The lock
   covers only re-reading installed state, deciding monotonicity, and the
   rename transaction, so a slow network cannot block another process. */
static int32_t proton_update_acquire_commit_lock(const char *current,
                                                 int *out_fd, char *error,
                                                 int32_t error_len) {
  char path[PROTON_UPDATE_MAX_PATH];
  int written = snprintf(path, sizeof(path), "%s.proton-update.lock", current);
  if (written < 0 || (size_t)written >= sizeof(path)) {
    proton_update_set_message(error, error_len,
                              "the update commit lock path is too long");
    return PROTON_ERR_PLATFORM;
  }
  int fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW,
                S_IRUSR | S_IWUSR);
  if (fd < 0) {
    proton_update_set_message(error, error_len,
                              "the update commit lock cannot be opened");
    return PROTON_ERR_PLATFORM;
  }
  struct stat info;
  if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) ||
      info.st_uid != geteuid()) {
    close(fd);
    proton_update_set_message(error, error_len,
                              "the update commit lock is not a private file");
    return PROTON_ERR_PLATFORM;
  }
  if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
    int lock_error = errno;
    close(fd);
    if (lock_error == EWOULDBLOCK || lock_error == EAGAIN) {
      proton_update_set_message(error, error_len,
                                "another process is installing an update");
      return PROTON_ERR_UPDATE_BUSY;
    }
    proton_update_set_message(error, error_len,
                              "the update commit lock cannot be acquired");
    return PROTON_ERR_PLATFORM;
  }
  *out_fd = fd;
  return PROTON_OK;
}

/* Reads the two names that say who signed a bundle.

   An absent team identifier is not a failure. An ad-hoc signature has none,
   and that is the normal state of an application that has not been through a
   Developer ID release -- reporting it as an error would mean refusing to
   update every unreleased build. */
static int proton_update_signing_identity(SecStaticCodeRef code,
                                          char *identifier, char *team) {
  identifier[0] = '\0';
  team[0] = '\0';
  CFDictionaryRef info = NULL;
  if (SecCodeCopySigningInformation(code, kSecCSSigningInformation, &info) !=
          errSecSuccess ||
      info == NULL) {
    return 0;
  }
  int ok = 1;
  CFStringRef value = CFDictionaryGetValue(info, kSecCodeInfoIdentifier);
  if (value == NULL ||
      !CFStringGetCString(value, identifier, PROTON_UPDATE_MAX_IDENTITY,
                          kCFStringEncodingUTF8)) {
    ok = 0;
  }
  value = CFDictionaryGetValue(info, kSecCodeInfoTeamIdentifier);
  if (value != NULL && !CFStringGetCString(value, team,
                                           PROTON_UPDATE_MAX_IDENTITY,
                                           kCFStringEncodingUTF8)) {
    ok = 0;
  }
  CFRelease(info);
  return ok;
}

/* Reports whether the staged bundle is intact and is the same application as
   the one it would replace.

   This is the check the archive signature cannot make. That signature covered
   the bytes that were downloaded, and stopped covering anything the moment
   they were expanded into files another process running as this user can
   write. What covers those files is the bundle's own seal.

   Identity is compared as well, because an intact seal only says a bundle was
   not altered -- not that it is this application. A validly signed copy of
   something else would pass the first check and fail this one. */
static int proton_update_verify_bundle(const char *staged, const char *installed,
                                       char *error, int32_t error_len) {
  SecStaticCodeRef staged_code = proton_update_static_code(staged);
  if (staged_code == NULL) {
    proton_update_set_message(error, error_len,
                              "the staged bundle cannot be read as an "
                              "application");
    return 0;
  }
  /* Nested code is checked as well as the resource seal. The engine framework
     and helper are signed separately by the packager, so leaving them out
     would exempt the largest part of the bundle from the check. */
  OSStatus status = SecStaticCodeCheckValidity(
      staged_code,
      kSecCSDefaultFlags | kSecCSCheckAllArchitectures | kSecCSCheckNestedCode,
      NULL);
  if (status == errSecCSUnsigned) {
    CFRelease(staged_code);
    proton_update_set_message(error, error_len,
                              "the staged bundle is not signed");
    return 0;
  }
  if (status != errSecSuccess) {
    CFRelease(staged_code);
    /* The status is reported as well as the sentence. Every way a seal can
       fail to cover a bundle reaches this line, and which one it was is the
       difference between a tampered download and a mis-signed release. */
    char detail[192];
    snprintf(detail, sizeof(detail),
             "the staged bundle does not match its code signature (OSStatus "
             "%d)",
             (int)status);
    proton_update_set_message(error, error_len, detail);
    return 0;
  }
  SecStaticCodeRef installed_code = proton_update_static_code(installed);
  if (installed_code == NULL) {
    CFRelease(staged_code);
    proton_update_set_message(
        error, error_len,
        "the installed application has no code signature to compare against");
    return 0;
  }
  char staged_identifier[PROTON_UPDATE_MAX_IDENTITY];
  char staged_team[PROTON_UPDATE_MAX_IDENTITY];
  char installed_identifier[PROTON_UPDATE_MAX_IDENTITY];
  char installed_team[PROTON_UPDATE_MAX_IDENTITY];
  int read = proton_update_signing_identity(staged_code, staged_identifier,
                                            staged_team) &&
             proton_update_signing_identity(installed_code,
                                            installed_identifier,
                                            installed_team);
  CFRelease(staged_code);
  CFRelease(installed_code);
  if (!read) {
    proton_update_set_message(error, error_len,
                              "the signing identity could not be read");
    return 0;
  }
  if (strcmp(staged_identifier, installed_identifier) != 0) {
    proton_update_set_message(
        error, error_len,
        "the staged bundle is signed as a different application");
    return 0;
  }
  /* Both teams absent is a match: two ad-hoc signatures. That is a weaker
     statement than two matching Developer ID teams -- an ad-hoc signature
     asserts no identity at all, so this only establishes that the bundle is
     intact and calls itself the same application. An application that ships
     with a Developer ID gets the strong form for free, because then the team
     is present and must be the same one. */
  if (strcmp(staged_team, installed_team) != 0) {
    proton_update_set_message(error, error_len,
                              "the staged bundle is signed by a different team");
    return 0;
  }
  return 1;
}

/* One private directory per installation owns both retained states. Names
   encode the only transition: previous.app is still a recovery copy;
   deleting.app has been confirmed obsolete and may be partially deleted.
   Historical sibling bundles are deliberately not adopted by this protocol. */
static int proton_update_retained_path(const char *current, char *path,
                                       size_t capacity) {
  char parent[PROTON_UPDATE_MAX_PATH];
  const char *name = strrchr(current, '/');
  if (name == NULL ||
      !proton_update_parent_path(current, parent, sizeof(parent))) {
    return 0;
  }
  int written = snprintf(path, capacity, "%s/.%s.proton-update", parent, name + 1);
  return written >= 0 && (size_t)written < capacity;
}

/* Called under the installation's existing commit lock. Never follow a link
   or adopt a directory writable by another user. Keep this directory in place
   after cleanup; only its two fixed children belong to the cleanup protocol. */
static int proton_update_open_retained(const char *current, int create,
                                       char *path, char *error, int32_t error_len) {
  if (!proton_update_retained_path(current, path, PROTON_UPDATE_MAX_PATH)) {
    proton_update_set_message(error, error_len,
                              "the retained update path is too long");
    return -1;
  }
  if (create && mkdir(path, S_IRWXU) != 0 && errno != EEXIST) {
    proton_update_set_message(error, error_len,
                              "cannot create the retained update directory");
    return -1;
  }
  int fd = open(path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
  struct stat info;
  struct stat installed;
  if (fd < 0 || fstat(fd, &info) != 0 || stat(current, &installed) != 0 ||
      info.st_uid != geteuid() || (info.st_mode & (S_IRWXG | S_IRWXO)) != 0 ||
      info.st_dev != installed.st_dev) {
    if (fd >= 0) {
      close(fd);
    }
    proton_update_set_message(error, error_len,
        "the retained update directory must be private, owned, and on the "
        "installation filesystem");
    return -1;
  }
  return fd;
}

/* An absent entry is 0, an owned physical directory is 1, anything else is -1.
   In particular, a symlink must never redirect recursive cleanup. */
static int proton_update_retained_entry(int fd, const char *name) {
  struct stat info;
  struct stat parent;
  if (fstatat(fd, name, &info, AT_SYMLINK_NOFOLLOW) != 0) {
    return errno == ENOENT ? 0 : -1;
  }
  return fstat(fd, &parent) == 0 && S_ISDIR(info.st_mode) &&
                 info.st_uid == geteuid() && info.st_dev == parent.st_dev
             ? 1
             : -1;
}

int32_t proton_update_cleanup_previous(char *error, int32_t error_len) {
  char current[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_bundle(current, sizeof(current))) {
    return PROTON_OK;
  }
  char storage[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_retained_path(current, storage, sizeof(storage))) {
    proton_update_set_message(error, error_len,
                              "the retained update path is too long");
    return PROTON_ERR_PLATFORM;
  }
  struct stat info;
  if (lstat(storage, &info) != 0 && errno == ENOENT) {
    /* Merely launching a bundle must not create update state or lock files. */
    return PROTON_OK;
  }
  int lock_fd = -1;
  int32_t status = proton_update_acquire_commit_lock(
      current, &lock_fd, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  int fd = proton_update_open_retained(current, 0, storage, error, error_len);
  if (fd < 0) {
    close(lock_fd);
    return PROTON_ERR_PLATFORM;
  }
  char previous[PROTON_UPDATE_MAX_PATH];
  char deleting[PROTON_UPDATE_MAX_PATH];
  int previous_length = snprintf(previous, sizeof(previous),
                                 "%s/previous.app", storage);
  int deleting_length = snprintf(deleting, sizeof(deleting),
                                 "%s/deleting.app", storage);
  int retained = proton_update_retained_entry(fd, "previous.app");
  int pending = proton_update_retained_entry(fd, "deleting.app");
  if (previous_length < 0 || (size_t)previous_length >= sizeof(previous) ||
      deleting_length < 0 || (size_t)deleting_length >= sizeof(deleting) ||
      retained < 0 || pending < 0 || (retained && pending)) {
    proton_update_set_message(error, error_len,
                              "the retained update state is invalid");
    status = PROTON_ERR_PLATFORM;
  } else if (retained) {
    proton_update_version_t current_version = {{0}};
    proton_update_version_t previous_version = {{0}};
    if (!proton_update_bundle_version(current, &current_version,
                                       error, error_len) ||
        !proton_update_bundle_version(previous, &previous_version,
                                       error, error_len)) {
      status = PROTON_ERR_INVALID_ARGUMENT;
    } else if (proton_update_compare_versions(previous_version, current_version) < 0) {
      /* Commit eligibility before touching contents. A later attempt resumes
         deleting.app without requiring its already-removed Info.plist or seal. */
      if (renameat(fd, "previous.app", fd, "deleting.app") != 0) {
        proton_update_set_message(
            error, error_len, "cannot mark the previous application for deletion");
        status = PROTON_ERR_PLATFORM;
      } else {
        pending = 1;
      }
    }
  }
  if (status == PROTON_OK && pending && !proton_update_remove_tree(deleting)) {
    char detail[PROTON_UPDATE_MAX_PATH + 128];
    snprintf(detail, sizeof(detail),
             "previous update cleanup failed at %s; cleanup will resume on "
             "the next launch", deleting);
    proton_update_set_message(error, error_len, detail);
    status = PROTON_ERR_PLATFORM;
  }
  close(fd);
  close(lock_fd);
  return status;
}

static int32_t proton_update_replace_bundle(const char *staged_bundle_path,
                                            const char *current,
                                            int *preserve_staging, char *error,
                                            int32_t error_len) {
  *preserve_staging = 0;
  char storage[PROTON_UPDATE_MAX_PATH];
  int fd = proton_update_open_retained(current, 1, storage, error, error_len);
  if (fd < 0) {
    return PROTON_ERR_PLATFORM;
  }
  int retained = proton_update_retained_entry(fd, "previous.app");
  int pending = proton_update_retained_entry(fd, "deleting.app");
  if (retained != 0 || pending != 0) {
    close(fd);
    proton_update_set_message(error, error_len,
        "a previous update still needs startup confirmation or cleanup "
        "before another installation");
    return PROTON_ERR_UPDATE_BUSY;
  }
  char previous[PROTON_UPDATE_MAX_PATH];
  int written = snprintf(previous, sizeof(previous), "%s/previous.app", storage);
  if (written < 0 || (size_t)written >= sizeof(previous)) {
    close(fd);
    proton_update_set_message(error, error_len,
                              "the retained application path is too long");
    return PROTON_ERR_PLATFORM;
  }
  close(fd);

  /* Two renames on one volume, with no partial bundle copies. If the second
     rename fails, restore the old application. A process crash between the
     renames leaves the intact recovery copy in the retained directory; this
     in-process installer cannot restore it until another process intervenes. */
  if (rename(current, previous) != 0) {
    proton_update_set_message(error, error_len,
                              "cannot move the installed application aside");
    return PROTON_ERR_PLATFORM;
  }
  if (rename(staged_bundle_path, current) != 0) {
    if (rename(previous, current) != 0) {
      *preserve_staging = 1;
      snprintf(proton_update_previous, sizeof(proton_update_previous), "%s",
               previous);
      proton_update_set_message(
          error, error_len,
          "the update could not be installed and the previous application "
          "could not be restored; it remains in the hidden retained update "
          "directory");
      return PROTON_ERR_PLATFORM;
    }
    proton_update_set_message(error, error_len,
                              "cannot move the staged application into place");
    return PROTON_ERR_PLATFORM;
  }

  /* The previous bundle is kept rather than deleted. Until the replacement has
     started once there is no evidence it works, and a copy that can be moved
     back by hand is the difference between a bad release and an unusable
     install. */
  snprintf(proton_update_previous, sizeof(proton_update_previous), "%s",
           previous);
  return PROTON_OK;
}

int32_t proton_update_stage_install_outcome(
    proton_update_stage_id_t stage, int32_t *out_outcome, char *error,
    int32_t error_len) {
  proton_update_relaunch_bundle[0] = '\0';
  if (out_outcome == NULL) {
    proton_update_set_message(error, error_len,
                              "an update install outcome is required");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  *out_outcome = PROTON_UPDATE_INSTALLED;
  proton_update_stage_slot_t *slot = NULL;
  int32_t status =
      proton_update_get_stage(stage, &slot, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  if (slot->written_size != slot->expected_size) {
    proton_update_set_message(
        error, error_len,
        "the staged update size does not match the signed size");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  if (slot->fd < 0 || close(slot->fd) != 0) {
    slot->fd = -1;
    proton_update_set_message(error, error_len,
                              "the update archive could not be closed");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_PLATFORM;
  }
  slot->fd = -1;

  char staged_bundle_path[PROTON_UPDATE_MAX_PATH];
  status = proton_update_expand_staged_archive(
      slot, staged_bundle_path,
      (int32_t)sizeof(staged_bundle_path), error, error_len);
  if (status != PROTON_OK) {
    proton_update_stage_release(slot, 1);
    return status;
  }

  char executable_dir[PROTON_UPDATE_MAX_PATH];
  snprintf(executable_dir, sizeof(executable_dir), "%s/Contents/MacOS",
           staged_bundle_path);
  if (!proton_update_is_directory(executable_dir)) {
    proton_update_set_message(
        error, error_len,
        "the staged bundle has no Contents/MacOS directory");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  char current[PROTON_UPDATE_MAX_PATH];
  if (!proton_update_running_bundle(current, sizeof(current))) {
    proton_update_set_message(
        error, error_len,
        "the running executable is not inside a .app bundle, so there is "
        "nothing to replace");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_UNSUPPORTED;
  }
  if (strcmp(current, staged_bundle_path) == 0) {
    proton_update_set_message(error, error_len,
                              "the staged bundle is the running bundle");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_INVALID_ARGUMENT;
  }

  int lock_fd = -1;
  status = proton_update_acquire_commit_lock(current, &lock_fd, error,
                                             error_len);
  if (status != PROTON_OK) {
    proton_update_stage_release(slot, 1);
    return status;
  }
  if (!proton_update_verify_bundle(staged_bundle_path, current, error,
                                   error_len)) {
    close(lock_fd);
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_INVALID_ARGUMENT;
  }

  proton_update_version_t staged_version = {{0}};
  proton_update_version_t current_version = {{0}};
  if (!proton_update_bundle_version(staged_bundle_path, &staged_version,
                                     error, error_len) ||
      !proton_update_bundle_version(current, &current_version, error,
                                     error_len)) {
    close(lock_fd);
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_UPDATE_VERSION_MISMATCH;
  }
  proton_update_version_t target_version = slot->target_version;
  if (proton_update_compare_versions(staged_version, target_version) != 0) {
    close(lock_fd);
    proton_update_set_message(
        error, error_len,
        "the staged application version does not match the signed manifest");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_UPDATE_VERSION_MISMATCH;
  }
  if (proton_update_compare_versions(target_version, current_version) < 0) {
    close(lock_fd);
    proton_update_set_message(
        error, error_len,
        "the staged update version is older than the installed application");
    proton_update_stage_release(slot, 1);
    return PROTON_ERR_UPDATE_ROLLBACK;
  }
  if (proton_update_compare_versions(target_version, current_version) == 0) {
    close(lock_fd);
    *out_outcome = PROTON_UPDATE_ALREADY_INSTALLED;
    snprintf(proton_update_relaunch_bundle, sizeof(proton_update_relaunch_bundle),
             "%s", current);
    proton_update_stage_release(slot, 1);
    return PROTON_OK;
  }
  int preserve_staging = 0;
  status = proton_update_replace_bundle(staged_bundle_path, current,
                                        &preserve_staging, error, error_len);
  if (status == PROTON_OK) {
    snprintf(proton_update_relaunch_bundle, sizeof(proton_update_relaunch_bundle),
             "%s", current);
  }
  close(lock_fd);
  proton_update_stage_release(slot, !preserve_staging);
  return status;
}

int32_t proton_update_stage_install(
    proton_update_stage_id_t stage, char *error, int32_t error_len) {
  int32_t outcome = PROTON_UPDATE_INSTALLED;
  return proton_update_stage_install_outcome(stage, &outcome, error, error_len);
}

int32_t proton_update_install(const char *archive,
                                         int32_t archive_len,
                                         const char *parent_dir, const char *target_version, char *error,
                                         int32_t error_len) {
  if (archive == NULL || archive_len <= 0) {
    proton_update_set_message(error, error_len, "the update archive is empty");
    return PROTON_ERR_INVALID_ARGUMENT;
  }
  proton_update_stage_id_t stage = PROTON_INVALID_HANDLE;
  int32_t status = proton_update_stage_begin_version(
      parent_dir, archive_len, target_version, &stage, error, error_len);
  if (status != PROTON_OK) {
    return status;
  }
  status = proton_update_stage_write(stage, archive, archive_len, error,
                                     error_len);
  if (status != PROTON_OK) {
    (void)proton_update_stage_abort(stage, NULL, 0);
    return status;
  }
  int32_t outcome = PROTON_UPDATE_INSTALLED;
  return proton_update_stage_install_outcome(stage, &outcome, error, error_len);
}

int32_t proton_update_relaunch(char *error, int32_t error_len) {
  if (proton_update_relaunch_bundle[0] == '\0') {
    proton_update_set_message(error, error_len, "no installed application is ready to launch");
    return PROTON_ERR_PLATFORM;
  }
  /* `-n` asks Launch Services for a new instance rather than activating one
     that is already running. It does not give the replacement a fresh
     environment: `open` passes this process's environment on, which was
     established by running it. */
  char *const argv[] = {"/usr/bin/open", "-n", proton_update_relaunch_bundle, NULL};
  if (!proton_update_run(argv)) {
    proton_update_set_message(error, error_len,
                              "cannot start the replaced application");
    return PROTON_ERR_PLATFORM;
  }
  /* This waits for `open` and reports what it said, which is more than the
     spawn succeeding: a missing or malformed bundle is refused here rather
     than silently reported as a relaunch.

     It is still not proof that the application is running. Launch Services
     accepts the request and decides afterwards, and it declines some locations
     -- an application under the per-user temporary directory, for instance --
     without telling anyone. `open` exits 0 in that case and so does
     LSOpenFromURLSpec, so there is nothing here to check. Success means the
     request was accepted. */
  return PROTON_OK;
}

#endif

/* Run after acquiring the application identity: a process can have loaded the
   old executable before replacement but reach App::run only after handoff. */
int32_t proton_update_validate_running_image(char *error, int32_t error_len) {
#if defined(__APPLE__)
  char executable[PROTON_UPDATE_MAX_PATH];
  uint32_t size = sizeof(executable);
  struct stat installed;
  struct proc_regionwithpathinfo running;
  memset(&running, 0, sizeof(running));
  if (_NSGetExecutablePath(executable, &size) != 0 ||
      stat(executable, &installed) != 0 ||
      proc_pidinfo(getpid(), PROC_PIDREGIONPATHINFO,
                   (uint64_t)(uintptr_t)_dyld_get_image_header(0),
                   &running, sizeof(running)) != sizeof(running) ||
      running.prp_vip.vip_vi.vi_stat.vst_ino != (uint64_t)installed.st_ino ||
      running.prp_vip.vip_vi.vi_stat.vst_dev != (uint32_t)installed.st_dev) {
    proton_update_set_message(error, error_len,
                              "the running executable was replaced; start the installed application again");
    return PROTON_ERR_DESTROYED;
  }
#elif defined(__linux__)
  const char *appimage = getenv("APPIMAGE");
  if (appimage != NULL && appimage[0] != '\0') {
    proton_update_version_t running = {{0}}, installed = {{0}};
    if (!proton_update_read_packaged_version(&running) ||
        !proton_update_read_version(appimage, &installed) || proton_update_compare_versions(running, installed) < 0) {
      proton_update_set_message(error, error_len,
                                "the running AppImage was replaced; start the installed application again");
      return PROTON_ERR_DESTROYED;
    }
  }
#else
  (void)error;
  (void)error_len;
#endif
  return PROTON_OK;
}
