#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif

#include "scheme.h"

#include "include/capi/cef_callback_capi.h"
#include "include/internal/cef_string.h"

#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

#include "../../proton_event.h"
#include "app_origin.h"
#include "strings.h"

#include "ref_count.h"

typedef enum {
  PROTON_RESOURCE_CREATED = 0,
  PROTON_RESOURCE_PENDING = 1,
  PROTON_RESOURCE_READY = 2,
  PROTON_RESOURCE_CANCELLED = 3,
} proton_engine_resource_state_t;

struct proton_engine_resource_handler {
  cef_resource_handler_t handler;
  proton_engine_ref_counted_t refs;
  proton_engine_resource_requests_t *owner; /* cleared under the resource lock */
  int64_t request_id;
  proton_window_id_t window;
  proton_view_id_t view;
  char *url;
  char *if_none_match;
  char *data;
  uint64_t len;
  char *mime_type;
  char *etag;
  char *cache_control;
  int status;
  uint64_t offset;
#ifdef _WIN32
  HANDLE file_handle;
#else
  int file_fd;
#endif
  int is_file_backed;
  proton_engine_resource_state_t state;
  cef_callback_t *open_callback;
  struct proton_engine_resource_handler *next;
};

#ifdef _WIN32
static SRWLOCK g_resource_lock = SRWLOCK_INIT;
static volatile LONG64 g_next_resource_request_id = 0;
#else
static pthread_mutex_t g_resource_lock = PTHREAD_MUTEX_INITIALIZER;
static atomic_int_fast64_t g_next_resource_request_id = 0;
#endif

static void proton_engine_resource_lock(void) {
#ifdef _WIN32
  AcquireSRWLockExclusive(&g_resource_lock);
#else
  (void)pthread_mutex_lock(&g_resource_lock);
#endif
}

static void proton_engine_resource_unlock(void) {
#ifdef _WIN32
  ReleaseSRWLockExclusive(&g_resource_lock);
#else
  (void)pthread_mutex_unlock(&g_resource_lock);
#endif
}

static int64_t proton_engine_next_resource_request_id(void) {
#ifdef _WIN32
  int64_t id = (int64_t)InterlockedIncrement64(&g_next_resource_request_id);
#else
  int64_t id = atomic_fetch_add_explicit(&g_next_resource_request_id, 1,
                                         memory_order_relaxed) +
               1;
#endif
  if (id > 0) {
    return id;
  }
#ifdef _WIN32
  InterlockedExchange64(&g_next_resource_request_id, 1);
#else
  atomic_store_explicit(&g_next_resource_request_id, 1,
                        memory_order_relaxed);
#endif
  return 1;
}

static void proton_engine_resource_registry_add_locked(
    proton_engine_resource_handler_t *handler) {
  handler->handler.base.add_ref(&handler->handler.base);
  handler->next = handler->owner->head;
  handler->owner->head = handler;
}

static int proton_engine_resource_registry_remove_locked(
    proton_engine_resource_handler_t *handler) {
  if (handler->owner == NULL) {
    return 0;
  }
  proton_engine_resource_handler_t **cursor = &handler->owner->head;
  while (*cursor != NULL) {
    if (*cursor == handler) {
      *cursor = handler->next;
      handler->next = NULL;
      handler->owner = NULL;
      return 1;
    }
    cursor = &(*cursor)->next;
  }
  return 0;
}

static proton_engine_resource_handler_t *
proton_engine_resource_registry_take_locked(
    proton_engine_resource_requests_t *owner, int64_t request_id) {
  proton_engine_resource_handler_t **cursor = &owner->head;
  while (*cursor != NULL) {
    proton_engine_resource_handler_t *handler = *cursor;
    if (handler->state == PROTON_RESOURCE_PENDING &&
        handler->request_id == request_id) {
      *cursor = handler->next;
      handler->next = NULL;
      handler->owner = NULL;
      return handler;
    }
    cursor = &handler->next;
  }
  return NULL;
}

static char *proton_engine_request_url(cef_request_t *request) {
  if (request == NULL) {
    return NULL;
  }
  return proton_engine_userfree_to_utf8(request->get_url(request));
}

static char *proton_engine_request_header(cef_request_t *request,
                                          const char *header_name) {
  if (request == NULL || header_name == NULL ||
      request->get_header_by_name == NULL) {
    return NULL;
  }
  cef_string_t name = {0};
  proton_engine_set_string(&name, header_name);
  cef_string_userfree_t value = request->get_header_by_name(request, &name);
  cef_string_clear(&name);
  return proton_engine_userfree_to_utf8(value);
}

static void proton_engine_resource_close_file(
    proton_engine_resource_handler_t *handler) {
  if (handler == NULL) {
    return;
  }
#ifdef _WIN32
  if (handler->file_handle != NULL &&
      handler->file_handle != INVALID_HANDLE_VALUE) {
    CloseHandle(handler->file_handle);
    handler->file_handle = INVALID_HANDLE_VALUE;
  }
#else
  if (handler->file_fd >= 0) {
    close(handler->file_fd);
    handler->file_fd = -1;
  }
#endif
}

static int proton_engine_etag_matches(const char *if_none_match,
                                      const char *etag) {
  if (if_none_match == NULL || etag == NULL || etag[0] == '\0') {
    return 0;
  }
  const size_t etag_len = strlen(etag);
  const char *cursor = if_none_match;
  while (*cursor != '\0') {
    while (*cursor == ' ' || *cursor == '\t' || *cursor == ',') {
      cursor++;
    }
    if (*cursor == '\0') {
      break;
    }
    const char *start = cursor;
    int in_quotes = 0;
    while (*cursor != '\0' && (in_quotes || *cursor != ',')) {
      if (*cursor == '"') {
        in_quotes = !in_quotes;
      }
      cursor++;
    }
    const char *end = cursor;
    while (end > start && (end[-1] == ' ' || end[-1] == '\t')) {
      end--;
    }
    size_t token_len = (size_t)(end - start);
    if (token_len == 1 && start[0] == '*') {
      return 1;
    }
    if (token_len >= 2 && (start[0] == 'W' || start[0] == 'w') &&
        start[1] == '/') {
      start += 2;
      token_len -= 2;
    }
    if (token_len == etag_len && memcmp(start, etag, etag_len) == 0) {
      return 1;
    }
  }
  return 0;
}

static int proton_engine_mime_is_textual(const char *mime_type) {
  if (mime_type == NULL) {
    return 1;
  }
  return strncmp(mime_type, "text/", 5) == 0 ||
         strcmp(mime_type, "application/json") == 0 ||
         strcmp(mime_type, "application/javascript") == 0 ||
         strcmp(mime_type, "image/svg+xml") == 0;
}

static void proton_engine_response_set_header(cef_response_t *response,
                                              const char *name_utf8,
                                              const char *value_utf8) {
  if (response == NULL || response->set_header_by_name == NULL ||
      name_utf8 == NULL || value_utf8 == NULL) {
    return;
  }
  cef_string_t name = {0};
  cef_string_t value = {0};
  proton_engine_set_string(&name, name_utf8);
  proton_engine_set_string(&value, value_utf8);
  response->set_header_by_name(response, &name, &value, 1);
  cef_string_clear(&name);
  cef_string_clear(&value);
}

static int proton_engine_resource_set_response(
    proton_engine_resource_handler_t *handler, int status,
    char *mime_type, char *data, size_t data_len) {
  if (handler == NULL || mime_type == NULL ||
      (data == NULL && data_len > 0)) {
    return 0;
  }
  handler->status = status;
  handler->mime_type = mime_type;
  handler->data = data;
  handler->len = (uint64_t)data_len;
  handler->offset = 0;
  handler->is_file_backed = 0;
  handler->state = PROTON_RESOURCE_READY;
  return 1;
}

static int proton_engine_resource_set_failure(
    proton_engine_resource_handler_t *handler) {
  static const char message[] = "Application resource request failed";
  char *mime_type = proton_engine_strdup("text/plain");
  char *data = (char *)malloc(sizeof(message) - 1);
  if (mime_type == NULL || data == NULL) {
    free(mime_type);
    free(data);
    return 0;
  }
  memcpy(data, message, sizeof(message) - 1);
  return proton_engine_resource_set_response(
      handler, 500, mime_type, data, sizeof(message) - 1);
}

static int proton_engine_publish_resource_request(
    proton_engine_resource_handler_t *handler) {
  proton_event_t *event =
      proton_event_create(PROTON_EVENT_RESOURCE_REQUESTED);
  if (event == NULL ||
      !proton_event_set_text(&event->url, handler->url)) {
    proton_event_destroy(event);
    return 0;
  }
  event->window = handler->window;
  event->view = handler->view;
  event->request_id = handler->request_id;
  return proton_event_publish(event);
}

static void proton_engine_publish_resource_cancellation(int64_t request_id) {
  proton_event_t *event =
      proton_event_create(PROTON_EVENT_RESOURCE_REQUEST_CANCELLED);
  if (event == NULL) {
    return;
  }
  event->request_id = request_id;
  (void)proton_event_publish(event);
}

static int CEF_CALLBACK proton_engine_resource_open(
    cef_resource_handler_t *self,
    cef_request_t *request,
    int *handle_request,
    cef_callback_t *callback) {
  proton_engine_resource_handler_t *handler =
      (proton_engine_resource_handler_t *)self;
  if (handler == NULL || handle_request == NULL || callback == NULL) {
    return 0;
  }
  char *if_none_match = proton_engine_request_header(request, "If-None-Match");

  proton_engine_resource_lock();
  if (handler->state != PROTON_RESOURCE_CREATED || handler->owner == NULL) {
    proton_engine_resource_unlock();
    free(if_none_match);
    *handle_request = 1;
    return 0;
  }
  free(handler->if_none_match);
  handler->if_none_match = if_none_match;
  handler->request_id = proton_engine_next_resource_request_id();
  callback->base.add_ref(&callback->base);
  handler->state = PROTON_RESOURCE_PENDING;
  handler->open_callback = callback;
  proton_engine_resource_unlock();

  *handle_request = 0;
  if (proton_engine_publish_resource_request(handler)) {
    return 1;
  }

  proton_engine_resource_lock();
  int registered = proton_engine_resource_registry_remove_locked(handler);
  if (!registered) {
    proton_engine_resource_unlock();
    return 1;
  }
  cef_callback_t *continuation = handler->open_callback;
  handler->open_callback = NULL;
  int prepared = proton_engine_resource_set_failure(handler);
  proton_engine_resource_unlock();
  if (continuation != NULL) {
    if (prepared) {
      continuation->cont(continuation);
    } else {
      continuation->cancel(continuation);
    }
    continuation->base.release(&continuation->base);
  }
  if (registered) {
    handler->handler.base.release(&handler->handler.base);
  }
  return 1;
}

static void CEF_CALLBACK proton_engine_resource_get_response_headers(
    cef_resource_handler_t *self,
    cef_response_t *response,
    int64_t *response_length,
    cef_string_t *redirect_url) {
  (void)redirect_url;
  proton_engine_resource_handler_t *handler =
      (proton_engine_resource_handler_t *)self;
  if (handler == NULL) {
    return;
  }
  if (response != NULL) {
    const char *mime_utf8 =
        handler->mime_type != NULL ? handler->mime_type : "text/plain";
    cef_string_t mime = {0};
    proton_engine_set_string(&mime, mime_utf8);
    response->set_status(response, handler->status);
    response->set_mime_type(response, &mime);
    cef_string_clear(&mime);
    if (proton_engine_mime_is_textual(mime_utf8)) {
      cef_string_t charset = {0};
      proton_engine_set_string(&charset, "utf-8");
      response->set_charset(response, &charset);
      cef_string_clear(&charset);
    }
    if (handler->etag != NULL) {
      proton_engine_response_set_header(response, "ETag", handler->etag);
    }
    if (handler->cache_control != NULL) {
      proton_engine_response_set_header(response, "Cache-Control",
                                        handler->cache_control);
    }
  }
  if (response_length != NULL) {
    *response_length =
        handler->status == 304 ? 0 : (int64_t)handler->len;
  }
}

static int CEF_CALLBACK proton_engine_resource_read(
    cef_resource_handler_t *self,
    void *data_out,
    int bytes_to_read,
    int *bytes_read,
    cef_resource_read_callback_t *callback) {
  (void)callback;
  proton_engine_resource_handler_t *handler =
      (proton_engine_resource_handler_t *)self;
  if (handler == NULL || data_out == NULL || bytes_read == NULL ||
      bytes_to_read <= 0) {
    return 0;
  }
  uint64_t remaining = handler->offset < handler->len
                           ? handler->len - handler->offset
                           : 0;
  if (remaining == 0) {
    proton_engine_resource_close_file(handler);
    *bytes_read = 0;
    return 0;
  }
  size_t to_read = remaining < (uint64_t)bytes_to_read
                       ? (size_t)remaining
                       : (size_t)bytes_to_read;
  if (handler->is_file_backed) {
#ifdef _WIN32
    if (handler->file_handle == NULL ||
        handler->file_handle == INVALID_HANDLE_VALUE) {
      *bytes_read = -2;
      return 0;
    }
    DWORD chunk = to_read > (size_t)MAXDWORD ? MAXDWORD : (DWORD)to_read;
    DWORD actual = 0;
    if (!ReadFile(handler->file_handle, data_out, chunk, &actual, NULL)) {
      proton_engine_resource_close_file(handler);
      *bytes_read = -2;
      return 0;
    }
    if (actual == 0) {
      proton_engine_resource_close_file(handler);
      *bytes_read = 0;
      return 0;
    }
    handler->offset += (uint64_t)actual;
    if (handler->offset >= handler->len) {
      proton_engine_resource_close_file(handler);
    }
    *bytes_read = (int)actual;
    return 1;
#else
    if (handler->file_fd < 0) {
      *bytes_read = -2;
      return 0;
    }
    ssize_t actual = 0;
    do {
      actual = read(handler->file_fd, data_out, to_read);
    } while (actual < 0 && errno == EINTR);
    if (actual < 0) {
      proton_engine_resource_close_file(handler);
      *bytes_read = -2;
      return 0;
    }
    if (actual == 0) {
      proton_engine_resource_close_file(handler);
      *bytes_read = 0;
      return 0;
    }
    handler->offset += (uint64_t)actual;
    if (handler->offset >= handler->len) {
      proton_engine_resource_close_file(handler);
    }
    *bytes_read = (int)actual;
    return 1;
#endif
  }
  memcpy(data_out, handler->data + (size_t)handler->offset, to_read);
  handler->offset += (uint64_t)to_read;
  *bytes_read = (int)to_read;
  return 1;
}

static void CEF_CALLBACK proton_engine_resource_cancel(
    cef_resource_handler_t *self) {
  proton_engine_resource_handler_t *handler =
      (proton_engine_resource_handler_t *)self;
  if (handler == NULL) {
    return;
  }
  proton_engine_resource_lock();
  if (handler->state != PROTON_RESOURCE_PENDING &&
      handler->state != PROTON_RESOURCE_CREATED) {
    proton_engine_resource_unlock();
    return;
  }
  int registered = proton_engine_resource_registry_remove_locked(handler);
  int64_t request_id = handler->request_id;
  cef_callback_t *continuation = handler->open_callback;
  handler->open_callback = NULL;
  handler->state = PROTON_RESOURCE_CANCELLED;
  proton_engine_resource_unlock();

  if (request_id > 0) {
    proton_engine_publish_resource_cancellation(request_id);
  }
  if (continuation != NULL) {
    continuation->base.release(&continuation->base);
  }
  if (registered) {
    handler->handler.base.release(&handler->handler.base);
  }
}

static int CEF_CALLBACK proton_engine_resource_handler_release(
    cef_base_ref_counted_t *base) {
  if (base == NULL) {
    return 0;
  }
  proton_engine_resource_handler_t *handler =
      (proton_engine_resource_handler_t *)base;
  int value = proton_engine_ref_decrement(&handler->refs);
  if (value <= 0) {
    proton_engine_resource_close_file(handler);
    free(handler->url);
    free(handler->if_none_match);
    free(handler->data);
    free(handler->mime_type);
    free(handler->etag);
    free(handler->cache_control);
    free(handler);
    return 1;
  }
  return 0;
}

static cef_resource_handler_t *proton_engine_resource_handler_create(
    proton_engine_resource_requests_t *owner,
    proton_window_id_t window, proton_view_id_t view, char *url) {
  proton_engine_resource_handler_t *handler =
      (proton_engine_resource_handler_t *)calloc(1, sizeof(*handler));
  if (handler == NULL) {
    free(url);
    return NULL;
  }
  proton_engine_init_ref_counted(
      (cef_base_ref_counted_t *)&handler->handler.base,
      sizeof(handler->handler), &handler->refs);
  handler->handler.base.release = proton_engine_resource_handler_release;
  handler->owner = owner;
  handler->window = window;
  handler->view = view;
  handler->url = url;
#ifdef _WIN32
  handler->file_handle = INVALID_HANDLE_VALUE;
#else
  handler->file_fd = -1;
#endif
  handler->state = PROTON_RESOURCE_CREATED;
  handler->handler.open = proton_engine_resource_open;
  handler->handler.get_response_headers =
      proton_engine_resource_get_response_headers;
  handler->handler.read = proton_engine_resource_read;
  handler->handler.cancel = proton_engine_resource_cancel;
  proton_engine_resource_lock();
  if (owner->closed) {
    proton_engine_resource_unlock();
    handler->handler.base.release(&handler->handler.base);
    return NULL;
  }
  /* Include handlers awaiting open, so shutdown also detaches late opens. */
  proton_engine_resource_registry_add_locked(handler);
  proton_engine_resource_unlock();
  return &handler->handler;
}

int32_t proton_engine_complete_resource_request(
    proton_engine_runtime_t *runtime, int64_t request_id, int32_t status,
    const char *mime_type, const void *data, size_t data_len) {
  if (request_id <= 0 || status < 100 || status > 599 || mime_type == NULL ||
      mime_type[0] == '\0' || (data == NULL && data_len > 0)) {
    return PROTON_ERR_INVALID_ARGUMENT;
  }

  char *mime_copy = proton_engine_strdup(mime_type);
  char *data_copy = NULL;
  if (data_len > 0) {
    data_copy = (char *)malloc(data_len);
    if (data_copy != NULL) {
      memcpy(data_copy, data, data_len);
    }
  }
  if (mime_copy == NULL || (data_len > 0 && data_copy == NULL)) {
    free(mime_copy);
    free(data_copy);
    return PROTON_ERR_ENGINE;
  }

  proton_engine_resource_lock();
  proton_engine_resource_handler_t *handler =
      proton_engine_resource_registry_take_locked(
          proton_engine_runtime_resource_requests(runtime), request_id);
  if (handler == NULL) {
    proton_engine_resource_unlock();
    free(mime_copy);
    free(data_copy);
    return PROTON_ERR_STALE_RESOURCE_REQUEST;
  }
  cef_callback_t *continuation = handler->open_callback;
  handler->open_callback = NULL;
  (void)proton_engine_resource_set_response(
      handler, status, mime_copy, data_copy, data_len);
  proton_engine_resource_unlock();

  if (continuation != NULL) {
    continuation->cont(continuation);
    continuation->base.release(&continuation->base);
  }
  handler->handler.base.release(&handler->handler.base);
  return PROTON_OK;
}

int32_t proton_engine_complete_resource_file(
    proton_engine_runtime_t *runtime, int64_t request_id,
    const char *mime_type, const char *file_path) {
  if (request_id <= 0 || mime_type == NULL || mime_type[0] == '\0' ||
      file_path == NULL || file_path[0] == '\0') {
    return PROTON_ERR_INVALID_ARGUMENT;
  }

  uint64_t file_size = 0;
  uint64_t mtime_ticks = 0;
  int opened_ok = 0;
#ifdef _WIN32
  HANDLE file_handle = INVALID_HANDLE_VALUE;
  int wide_len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, file_path,
                                     -1, NULL, 0);
  if (wide_len > 0) {
    wchar_t *wide_path = (wchar_t *)malloc((size_t)wide_len * sizeof(wchar_t));
    if (wide_path != NULL) {
      if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, file_path, -1,
                              wide_path, wide_len) > 0) {
        file_handle = CreateFileW(
            wide_path, GENERIC_READ,
            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
            OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN,
            NULL);
      }
      free(wide_path);
    }
  }
  if (file_handle != INVALID_HANDLE_VALUE) {
    BY_HANDLE_FILE_INFORMATION info;
    if (GetFileInformationByHandle(file_handle, &info) &&
        (info.dwFileAttributes &
         (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_DEVICE)) == 0) {
      file_size =
          ((uint64_t)info.nFileSizeHigh << 32) | (uint64_t)info.nFileSizeLow;
      mtime_ticks = ((uint64_t)info.ftLastWriteTime.dwHighDateTime << 32) |
                    (uint64_t)info.ftLastWriteTime.dwLowDateTime;
      if (file_size <= (uint64_t)INT64_MAX) {
        opened_ok = 1;
      }
    }
    if (!opened_ok) {
      CloseHandle(file_handle);
      file_handle = INVALID_HANDLE_VALUE;
    }
  }
#else
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif
  int file_fd = open(file_path, O_RDONLY | O_CLOEXEC);
  if (file_fd >= 0) {
    struct stat st;
    if (fstat(file_fd, &st) == 0 && S_ISREG(st.st_mode) && st.st_size >= 0) {
      file_size = (uint64_t)st.st_size;
#if defined(__APPLE__)
      mtime_ticks = (uint64_t)st.st_mtimespec.tv_sec * 1000000000ULL +
                    (uint64_t)st.st_mtimespec.tv_nsec;
#else
      mtime_ticks = (uint64_t)st.st_mtim.tv_sec * 1000000000ULL +
                    (uint64_t)st.st_mtim.tv_nsec;
#endif
      opened_ok = 1;
    }
    if (!opened_ok) {
      close(file_fd);
      file_fd = -1;
    }
  }
#endif

  if (!opened_ok) {
    static const char not_found[] = "Not Found";
    return proton_engine_complete_resource_request(
        runtime, request_id, 404, "text/plain", not_found,
        sizeof(not_found) - 1);
  }

  char etag_buf[64];
  snprintf(etag_buf, sizeof(etag_buf), "\"%llx-%llx\"",
           (unsigned long long)file_size, (unsigned long long)mtime_ticks);
  char *mime_copy = proton_engine_strdup(mime_type);
  char *etag_copy = proton_engine_strdup(etag_buf);
  char *cache_copy =
      proton_engine_strdup("public, max-age=0, must-revalidate");
  if (mime_copy == NULL || etag_copy == NULL || cache_copy == NULL) {
    free(mime_copy);
    free(etag_copy);
    free(cache_copy);
#ifdef _WIN32
    CloseHandle(file_handle);
#else
    close(file_fd);
#endif
    return PROTON_ERR_ENGINE;
  }

  proton_engine_resource_lock();
  proton_engine_resource_handler_t *handler =
      proton_engine_resource_registry_take_locked(
          proton_engine_runtime_resource_requests(runtime), request_id);
  if (handler == NULL) {
    proton_engine_resource_unlock();
    free(mime_copy);
    free(etag_copy);
    free(cache_copy);
#ifdef _WIN32
    CloseHandle(file_handle);
#else
    close(file_fd);
#endif
    return PROTON_ERR_STALE_RESOURCE_REQUEST;
  }

  cef_callback_t *continuation = handler->open_callback;
  handler->open_callback = NULL;
  handler->mime_type = mime_copy;
  handler->etag = etag_copy;
  handler->cache_control = cache_copy;
  handler->offset = 0;
  if (proton_engine_etag_matches(handler->if_none_match, etag_buf)) {
#ifdef _WIN32
    CloseHandle(file_handle);
#else
    close(file_fd);
#endif
    handler->status = 304;
    handler->len = 0;
    handler->is_file_backed = 0;
  } else if (file_size == 0) {
#ifdef _WIN32
    CloseHandle(file_handle);
#else
    close(file_fd);
#endif
    handler->status = 200;
    handler->len = 0;
    handler->is_file_backed = 0;
  } else {
    handler->status = 200;
    handler->len = file_size;
    handler->is_file_backed = 1;
#ifdef _WIN32
    handler->file_handle = file_handle;
#else
    handler->file_fd = file_fd;
#endif
  }
  handler->state = PROTON_RESOURCE_READY;
  proton_engine_resource_unlock();

  if (continuation != NULL) {
    continuation->cont(continuation);
    continuation->base.release(&continuation->base);
  }
  handler->handler.base.release(&handler->handler.base);
  return PROTON_OK;
}

void proton_engine_cancel_resource_requests(proton_engine_runtime_t *runtime) {
  proton_engine_resource_requests_t *owner =
      proton_engine_runtime_resource_requests(runtime);
  proton_engine_resource_lock();
  proton_engine_resource_handler_t *pending = owner->head;
  owner->head = NULL;
  owner->closed = 1;
  for (proton_engine_resource_handler_t *handler = pending;
       handler != NULL; handler = handler->next) {
    handler->owner = NULL;
    handler->state = PROTON_RESOURCE_CANCELLED;
  }
  proton_engine_resource_unlock();

  while (pending != NULL) {
    proton_engine_resource_handler_t *handler = pending;
    pending = handler->next;
    handler->next = NULL;
    cef_callback_t *continuation = handler->open_callback;
    handler->open_callback = NULL;
    if (continuation != NULL) {
      continuation->cancel(continuation);
      continuation->base.release(&continuation->base);
    }
    handler->handler.base.release(&handler->handler.base);
  }
}

cef_resource_handler_t *CEF_CALLBACK proton_engine_scheme_create(
    cef_scheme_handler_factory_t *self,
    cef_browser_t *browser,
    cef_frame_t *frame,
    const cef_string_t *scheme_name,
    cef_request_t *request) {
  (void)self;
  (void)frame;
  (void)scheme_name;
  char *url = proton_engine_request_url(request);
  if (!proton_engine_url_is_proton(url)) {
    free(url);
    return NULL;
  }

  proton_window_id_t window_id = PROTON_INVALID_HANDLE;
  proton_view_id_t view_id = PROTON_INVALID_HANDLE;
  proton_engine_window_lock();
  proton_engine_window_t *window =
      proton_engine_window_lookup_browser(browser);
  proton_engine_view_t *view =
      window == NULL ? proton_engine_window_lookup_view_browser(browser)
                     : NULL;
  if (window != NULL) {
    window_id = proton_engine_window_public_id(window);
  } else if (view != NULL) {
    window_id = proton_engine_view_window_public_id(view);
    view_id = proton_engine_view_public_id(view);
  }
  proton_engine_resource_requests_t *owner =
      proton_engine_contents_resource_requests(window, view);
  cef_resource_handler_t *handler = NULL;
  if (window_id != PROTON_INVALID_HANDLE && owner != NULL) {
    handler = proton_engine_resource_handler_create(
        owner, window_id, view_id, url);
  } else {
    free(url);
  }
  proton_engine_window_unlock();
  return handler;
}

void proton_engine_register_app_custom_schemes(
    cef_scheme_registrar_t *registrar) {
  if (registrar == NULL) {
    return;
  }
  cef_string_t scheme = {0};
  proton_engine_set_string(&scheme, "proton");
  registrar->add_custom_scheme(
      registrar, &scheme,
      CEF_SCHEME_OPTION_STANDARD | CEF_SCHEME_OPTION_SECURE |
          CEF_SCHEME_OPTION_CORS_ENABLED | CEF_SCHEME_OPTION_FETCH_ENABLED);
  cef_string_clear(&scheme);
}

int proton_engine_register_app_scheme_factory(
    cef_scheme_handler_factory_t *factory) {
  if (factory == NULL) {
    return 0;
  }
  cef_string_t scheme = {0};
  proton_engine_set_string(&scheme, "proton");
  int ok = cef_register_scheme_handler_factory(&scheme, NULL, factory);
  cef_string_clear(&scheme);
  if (!ok) {
    return 0;
  }
  cef_string_t https_scheme = {0};
  cef_string_t app_domain = {0};
  proton_engine_set_string(&https_scheme, PROTON_ENGINE_APP_SCHEME);
  proton_engine_set_string(&app_domain, PROTON_ENGINE_APP_DOMAIN);
  ok = cef_register_scheme_handler_factory(&https_scheme, &app_domain,
                                           factory);
  cef_string_clear(&https_scheme);
  cef_string_clear(&app_domain);
  return ok;
}
