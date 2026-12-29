// SPDX-License-Identifier: MIT
#ifndef LIBRUSTYAXE_GEOJSON_H
#define LIBRUSTYAXE_GEOJSON_H
#include <stdbool.h>
#include <stddef.h>

/* GeoJSON polygon reader backed by librustyaxe's strict JSON parser.
 * Calls are synchronous, input is untrusted, and coordinates are WGS84
 * longitude/latitude. Ring indices reset for each polygon; ring zero is
 * exterior, subsequent rings are holes. */
typedef struct {
   double longitude, latitude;
} axe_geojson_position_t;
typedef bool (*axe_geojson_ring_fn)(void *user, size_t feature_index,
   size_t polygon_index, size_t ring_index,
   const axe_geojson_position_t *points, size_t count);

/* Supports FeatureCollection, Feature, Polygon and MultiPolygon.
 * Ignores geometries that are explicitly null, and rejects malformed ones.
 * Returns false on invalid input, size/complexity limits or callback failure.
 * max input: 8 MiB; max 2048 features, 512 rings per feature, 131072
 * coordinates per document. Callback point storage is only valid until return. */
bool axe_geojson_visit_polygons(const char *json, size_t length,
                               axe_geojson_ring_fn callback, void *user);
#endif
