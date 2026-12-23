#ifndef PEARE_OPENER_H
#define PEARE_OPENER_H
#include <peare/peare_types.h>
#if defined(_WIN32) && defined(PEARE_OPENER_BUILD)
# define PEARE_OPENER_API __declspec(dllexport)
#elif defined(_WIN32)
# define PEARE_OPENER_API __declspec(dllimport)
#elif defined(__OS2__) && defined(PEARE_OPENER_BUILD)
# define PEARE_OPENER_API __declspec(dllexport)
#elif defined(__OS2__)
# define PEARE_OPENER_API __declspec(dllimport)
#elif defined(__GNUC__) && __GNUC__ >= 4
# define PEARE_OPENER_API __attribute__((visibility("default")))
#else
# define PEARE_OPENER_API
#endif
#ifdef __cplusplus
extern "C" {
#endif

PEARE_OPENER_API peare_status peare_opener_create(peare_opener_handle *out_opener);
PEARE_OPENER_API void peare_opener_destroy(peare_opener_handle opener);
PEARE_OPENER_API peare_status peare_opener_set_password(peare_opener_handle opener,
                                                        const char *password_utf8);
/* Select a VBM point number, or its 1-based position for fractional or zero numbers. */
PEARE_OPENER_API peare_status peare_opener_set_veeam_restore_point(peare_opener_handle opener,
                                                                  uint64_t number);
/* Copies the key bytes; pass NULL and zero length to clear the key. */
PEARE_OPENER_API peare_status peare_opener_set_tibx_private_key(peare_opener_handle opener,
                                                                const uint8_t *bytes,
                                                                size_t length);
PEARE_OPENER_API peare_status peare_opener_set_tibx_key_passphrase(peare_opener_handle opener,
                                                                   const char *passphrase_utf8);
/* Positioned reads can occur concurrently. Short reads are retried.
 * See API_OPENER.md for errors, lifetime and callback requirements. */
typedef peare_status (*peare_source_read_callback)(void *context, uint64_t offset,
                                                   uint8_t *buffer, size_t capacity,
                                                   size_t *out_read);
typedef void (*peare_source_release_callback)(void *context);

/* name_utf8 is an optional format hint, not a path. Peare retains context
 * on success and invokes release after the last dependent handle is destroyed. */
PEARE_OPENER_API peare_status peare_source_create_callback(
    uint64_t length, const char *name_utf8, void *context,
    peare_source_read_callback read, peare_source_release_callback release,
    peare_source_handle *out_source);
/* Open files and nested resources through the same source interface.
 */
PEARE_OPENER_API peare_status peare_resource_get_source(peare_resource_handle resource,
                                                        peare_source_handle *out_source);
PEARE_OPENER_API peare_status peare_opener_open(peare_opener_handle opener,
                                                peare_source_handle source);
/* Open an ordered set of physical sources without concatenating them. */
PEARE_OPENER_API peare_status peare_opener_open_parts(peare_opener_handle opener,
                                                      const peare_source_handle *parts,
                                                      size_t part_count);
PEARE_OPENER_API void peare_source_destroy(peare_source_handle source);

/* Convenience shim over the unified path: open a file by path. */
PEARE_OPENER_API peare_status peare_opener_open_file(peare_opener_handle opener, const char *path_utf8);
/* Probe directory-backed containers without opening or enumerating their contents. */
PEARE_OPENER_API peare_status peare_opener_probe_directory(const char *path_utf8,
                                                          peare_container_format *out_format);
PEARE_OPENER_API peare_status peare_opener_close(peare_opener_handle opener);
PEARE_OPENER_API peare_status peare_opener_get_container_format(
    peare_opener_handle opener, peare_container_format *out_format);
PEARE_OPENER_API peare_status peare_opener_get_description(
    peare_opener_handle opener, peare_blob *out_description_utf8);
PEARE_OPENER_API peare_status peare_opener_get_source_file_count(
    peare_opener_handle opener, size_t *out_count);
PEARE_OPENER_API peare_status peare_opener_get_source_file_path(
    peare_opener_handle opener, size_t index, peare_blob *out_path_utf8);
PEARE_OPENER_API peare_status peare_opener_get_folder_count(peare_opener_handle opener, size_t *out_count);
PEARE_OPENER_API peare_status peare_opener_get_folder_type(peare_opener_handle opener,
                                                    size_t folder_index,
                                                    peare_blob *out_type_utf8);
PEARE_OPENER_API peare_status peare_opener_get_resource_count(peare_opener_handle opener,
                                                       size_t folder_index,
                                                       size_t *out_count);
PEARE_OPENER_API peare_status peare_opener_open_resource_at(peare_opener_handle opener,
                                                     size_t folder_index,
                                                     size_t resource_index,
                                                     peare_resource_handle *out_resource);
PEARE_OPENER_API peare_status peare_opener_find_resource(peare_opener_handle opener,
                                                  const char *type_utf8,
                                                  const char *identifier_utf8,
                                                  const char *preferred_language_utf8,
                                                  peare_resource_handle *out_resource);
PEARE_OPENER_API void peare_resource_destroy(peare_resource_handle resource);
PEARE_OPENER_API peare_status peare_resource_get_payload(peare_resource_handle resource, peare_blob *out_payload);
PEARE_OPENER_API peare_status peare_resource_read(peare_resource_handle resource,
                                                  uint64_t offset,
                                                  uint8_t *buffer,
                                                  size_t capacity,
                                                  size_t *out_read);
PEARE_OPENER_API peare_status peare_resource_read_original(peare_resource_handle resource,
                                                           uint64_t offset,
                                                           uint8_t *buffer,
                                                           size_t capacity,
                                                           size_t *out_read);
PEARE_OPENER_API peare_status peare_resource_get_context(peare_resource_handle resource,
                                                  peare_resource_context *out_context);
PEARE_OPENER_API peare_status peare_resource_get_archive_path(
    peare_resource_handle resource, peare_blob *out_path_utf8);
PEARE_OPENER_API peare_status peare_resource_get_converted_extensions(
    peare_resource_handle resource, peare_blob_array *out_extensions_utf8);
PEARE_OPENER_API peare_status peare_resource_convert(
    peare_resource_handle resource, const char *extension_utf8, peare_blob_array *out_files);
PEARE_OPENER_API void peare_resource_conversion_array_free(peare_blob_array *array);
PEARE_OPENER_API void peare_resource_context_free(peare_resource_context *context);
PEARE_OPENER_API const char *peare_status_message(peare_status status);

#ifdef __cplusplus
}
#endif
#endif
