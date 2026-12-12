/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ALBUM_ARTIST_H
#define ALBUM_ARTIST_H

#include <stdint.h>

/* Tokens belong to the native TrackData string cache and expire on library reload.
 * Zero means absent. */
int album_artist_imported(void);
uint32_t album_artist_token(const void *record);
uint32_t album_artist_sort_token(const void *record, int album_artist);
uint32_t album_artist_read(const void *record, uint16_t *text, uint32_t max_units);

uint32_t album_artist_import_tracks(uint32_t reader, const void *next);
uint32_t album_artist_skip_mhod_file(uint32_t file, uint32_t body_bytes, uint32_t record,
                                     uint32_t mhod_type, const void *next);
uint32_t album_artist_skip_mhod_reader(uint32_t reader, uint32_t body_bytes, uint32_t record,
                                       uint32_t mhod_type, const void *next);
uint32_t album_artist_destroy_tracks(uint32_t track_data, const void *next);
void album_artist_unload(void);

#endif
