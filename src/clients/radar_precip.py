#!/usr/bin/env python3
"""Streaming radar-gauge precipitation client & lossless native GRIB cropper.

Downloads operational NOAA Stage IV (4 km daily 24h) and NOAA MRMS (1 km hourly
01h) precipitation archives, crops each GRIB1/GRIB2 file immediately in memory
to a buffered Prairie Pothole Region (ND/SD/MN/IA/MT) bounding box while
preserving exact native GRIB format and grid geometry, and optionally archives
completed years (.tar.zst) to Google Drive.

Architecture:
  - Explicit `FetchStatus` state enum for per-file cache/download outcomes.
  - `WorkerRuntime` encapsulates per-process ecCodes cropper, HTTP session,
    and shared cross-process rate limiter state.
  - `RadarDatasetClient` abstract base class standardizes all three datasets
    (`StageFourIemClient`, `MrmsAwsClient`, `MrmsIemClient`) under a uniform
    yearly fetch + manifest + Drive-backup interface.

Usage examples:
  python src/clients/radar_precip.py --datasets stage4 --workers 3 --backup-drive
  python src/clients/radar_precip.py --datasets mrms_s3 --workers 8 --backup-drive
  python src/clients/radar_precip.py --datasets mrms_iem --workers 2 --iem-rps 2.5 --backup-drive
  python src/clients/radar_precip.py --datasets stage4 mrms_s3 mrms_iem --backup-drive
"""

from __future__ import annotations

import abc
import argparse
import ctypes
import datetime as datetime_module
import enum
import gzip
import json
import multiprocessing as multiprocessing_module
import os
import re
import shlex
import subprocess
import tempfile
import time
import urllib.parse
import xml.etree.ElementTree as xml_element_tree
from concurrent.futures import ProcessPoolExecutor, as_completed
from dataclasses import dataclass
from pathlib import Path
from typing import Callable, Dict, Iterable, List, Optional, Tuple

import numpy as np
import requests
from rasterio.io import MemoryFile
from rasterio.warp import transform as transform_coordinates

# ---------------------------------------------------------------------------
# Spatial Extent & Dataset Date Ranges
# ---------------------------------------------------------------------------

# Buffered bounding box (~2 deg / ~200 km) around 5-state PPR PLSS quarters
BBOX_MIN_LONGITUDE_DEGREES = -118.5
BBOX_MAX_LONGITUDE_DEGREES = -87.0
BBOX_MIN_LATITUDE_DEGREES  = 37.5
BBOX_MAX_LATITUDE_DEGREES  = 52.0
WGS84_CRS_EPSG_STRING      = "EPSG:4326"
DEGREES_FULL_CIRCLE        = 360.0
DEGREES_HALF_CIRCLE        = 180.0

DEFAULT_OUTPUT_DIRECTORY   = Path(__file__).resolve().parents[2] / "data" / "radar_precip"
DEFAULT_END_DATE           = datetime_module.date(2026, 12, 1)

STAGE_FOUR_START_DATE      = datetime_module.date(2002, 1, 1)
MRMS_IEM_START_DATE        = datetime_module.date(2015, 5, 1)
MRMS_IEM_END_DATE          = datetime_module.date(2020, 10, 13)
MRMS_AWS_START_DATE        = datetime_module.date(2020, 10, 14)

STAGE_FOUR_SUBDIRECTORY    = "stage4_24h"
MRMS_AWS_SUBDIRECTORY      = "mrms_multisensor_01h"
MRMS_IEM_SUBDIRECTORY      = "mrms_gaugecorr_01h"

# ---------------------------------------------------------------------------
# Remote HTTP Endpoints, Retries, & Rate Limiting
# ---------------------------------------------------------------------------

HTTP_USER_AGENT               = "open-ppr-tile-research/1.0 (hydrology-radar-precip-fetcher)"
IEM_STAGE_FOUR_BASE_URL       = "https://mesonet.agron.iastate.edu/archive/data"
IEM_MRMS_BASE_URL             = "https://mtarchive.geol.iastate.edu"
AWS_MRMS_BASE_URL             = "https://noaa-mrms-pds.s3.amazonaws.com"
AWS_MRMS_PRODUCT_PREFIX       = "CONUS/MultiSensor_QPE_01H_Pass2_00.00"
AWS_S3_XML_NAMESPACE          = {"s3": "http://s3.amazonaws.com/doc/2006-03-01/"}
AWS_S3_LIST_MAX_KEYS          = 1000
AWS_S3_LIST_MAX_ATTEMPTS      = 5
AWS_S3_LIST_TIMEOUT_SECONDS   = 30
AWS_S3_LIST_BACKOFF_BASE_SEC  = 1.5

HTTP_POOL_CONNECTIONS         = 4
HTTP_POOL_MAX_SIZE            = 4
HTTP_DEFAULT_MAX_RETRIES      = 6
HTTP_DEFAULT_TIMEOUT_SECONDS  = 45
HTTP_RETRY_BACKOFF_BASE_SEC   = 1.5
HTTP_RETRY_BACKOFF_CAP_SEC    = 30.0
HTTP_EXCEPTION_BACKOFF_BASE   = 1.0
HTTP_EXCEPTION_BACKOFF_CAP    = 20.0
HTTP_STATUS_OK                = 200
HTTP_STATUS_NOT_FOUND         = 404
HTTP_STATUS_FAILED_TRANSPORT  = -1
HTTP_RETRYABLE_STATUS_CODES   = (429, 500, 502, 503, 504)
DEFAULT_AWS_WORKER_COUNT      = 6
DEFAULT_IEM_WORKER_COUNT      = 2
DEFAULT_IEM_REQUESTS_PER_SEC  = 2.5

# ---------------------------------------------------------------------------
# ecCodes GRIB Cropping & File Validation Constants
# ---------------------------------------------------------------------------

ECCODES_LIBRARY_CANDIDATES = [
    "/opt/homebrew/lib/libeccodes.dylib",
    "/usr/local/lib/libeccodes.dylib",
    "libeccodes.dylib",
    "libeccodes.so",
]
ECCODES_STRING_BUFFER_BYTES   = 256
GRIB_EDITION_ONE              = 1
GRIB_SCAN_POSITIVE_FLAG       = 1
GRIB_GRID_TYPE_REGULAR_LL     = "regular_ll"
GRIB_GRID_TYPE_POLAR_STEREO   = "polar_stereographic"
GRIB_SIMPLE_PACKING_TYPE      = "grid_simple"
GRIB_SIGNATURE_COORD_DECIMALS = 6
PERIMETER_SAMPLE_POINT_COUNT  = 64
POLAR_CROP_BORDER_CELLS       = 3
GRIB1_CORNER_SEARCH_CELLS     = 15
GRIB1_MILLIDEGREE_DECIMALS    = 3
PIXEL_CENTER_OFFSET           = 0.5
MIN_VALID_GRIB_BYTES          = 128
HOURS_PER_COMPLETE_DAY        = 24
GZIP_SUFFIX_CHARACTER_COUNT   = 3

# ---------------------------------------------------------------------------
# Progress Logging, Manifests, & Google Drive Backup Constants
# ---------------------------------------------------------------------------

STAGE_FOUR_LOG_INTERVAL_FILES = 50
MRMS_AWS_LOG_INTERVAL_DAYS    = 25
MRMS_IEM_LOG_INTERVAL_DAYS    = 15
BYTES_PER_MEGABYTE            = 1e6
MANIFEST_MAX_NOTE_SAMPLES     = 50
MANIFEST_JSON_INDENT_SPACES   = 2

DEFAULT_GDRIVE_PARENT_ID      = "1Fgwp5C2bjxOx5pfRFJTDlHPzxqgMT6TD"
DEFAULT_GDRIVE_SUBFOLDER      = "radar_precip"
GDRIVE_CLI_MAX_RETRIES        = 6
GDRIVE_RETRY_BACKOFF_BASE_SEC = 2.0
GDRIVE_RETRY_BACKOFF_CAP_SEC  = 45.0
ZSTD_COMPRESSION_LEVEL        = 3
UNKNOWN_REMOTE_FILE_SIZE      = -1

MRMS_FILENAME_TIMESTAMP_REGEX = re.compile(r"_(\d{8})-(\d{2})\d{4}\.grib2\.gz$")
HTML_GRIB_GZ_HREF_REGEX       = re.compile(r'href="([^"]+\.grib2\.gz)"')
GDRIVE_FOLDER_ID_REGEX        = re.compile(r"ID:\s*([A-Za-z0-9_-]+)")


# ---------------------------------------------------------------------------
# Explicit State Enums & Structured Task/Result Records
# ---------------------------------------------------------------------------

class FetchStatus(str, enum.Enum):
    """Explicit outcome states for a single GRIB download-and-crop task."""
    DOWNLOADED     = "ok"
    CACHED_SKIP    = "skip"
    MISSING_REMOTE = "missing"
    FAILED         = "err"


@dataclass(frozen=True)
class GribFetchTask:
    """Single remote GRIB download and in-memory crop specification."""
    source_url: str
    output_path: str
    is_gzipped: bool


@dataclass(frozen=True)
class GribFetchOutcome:
    """Result returned by a worker for one GRIB file."""
    status: FetchStatus
    output_path: str
    byte_count: int
    detail_message: str


# ---------------------------------------------------------------------------
# Per-Process ecCodes C Wrapper (Lossless Native GRIB1 & GRIB2 Cropping)
# ---------------------------------------------------------------------------

class EcCodesCropper:
    """In-process lossless native GRIB1/GRIB2 spatial subsetter via libeccodes."""

    def __init__(
        self,
        min_longitude: float,
        max_longitude: float,
        min_latitude: float,
        max_latitude: float,
    ) -> None:
        self.min_longitude = min_longitude
        self.max_longitude = max_longitude
        self.min_latitude  = min_latitude
        self.max_latitude  = max_latitude
        self.library       = self._load_eccodes_library()
        self._bind_c_signatures()
        # Cache exact index crop plans per grid signature so static grids solve CRS once
        self._crop_plan_cache: Dict[Tuple, Dict] = {}

    @staticmethod
    def _load_eccodes_library() -> ctypes.CDLL:
        last_error: Optional[OSError] = None
        for candidate_path in ECCODES_LIBRARY_CANDIDATES:
            if os.path.sep in candidate_path and not os.path.exists(candidate_path):
                continue
            try:
                return ctypes.CDLL(candidate_path)
            except OSError as error_object:
                last_error = error_object
        raise RuntimeError(
            f"Could not load libeccodes from {ECCODES_LIBRARY_CANDIDATES}: {last_error}"
        )

    def _bind_c_signatures(self) -> None:
        # Declare ctypes argument and return types for all libeccodes calls
        library = self.library
        void_ptr   = ctypes.c_void_p
        char_ptr   = ctypes.c_char_p
        int_type   = ctypes.c_int
        long_type  = ctypes.c_long
        double_type = ctypes.c_double
        size_type  = ctypes.c_size_t

        library.codes_handle_new_from_message_copy.argtypes = [void_ptr, void_ptr, size_type]
        library.codes_handle_new_from_message_copy.restype  = void_ptr
        library.codes_handle_delete.argtypes                = [void_ptr]
        library.codes_handle_delete.restype                 = int_type
        library.codes_get_long.argtypes                     = [void_ptr, char_ptr, ctypes.POINTER(long_type)]
        library.codes_get_long.restype                      = int_type
        library.codes_set_long.argtypes                     = [void_ptr, char_ptr, long_type]
        library.codes_set_long.restype                      = int_type
        library.codes_get_double.argtypes                   = [void_ptr, char_ptr, ctypes.POINTER(double_type)]
        library.codes_get_double.restype                    = int_type
        library.codes_set_double.argtypes                   = [void_ptr, char_ptr, double_type]
        library.codes_set_double.restype                    = int_type
        library.codes_get_size.argtypes                     = [void_ptr, char_ptr, ctypes.POINTER(size_type)]
        library.codes_get_size.restype                      = int_type
        library.codes_get_double_array.argtypes = [
            void_ptr, char_ptr, ctypes.POINTER(double_type), ctypes.POINTER(size_type)
        ]
        library.codes_get_double_array.restype = int_type
        library.codes_set_double_array.argtypes = [
            void_ptr, char_ptr, ctypes.POINTER(double_type), size_type
        ]
        library.codes_set_double_array.restype = int_type
        library.codes_get_string.argtypes = [
            void_ptr, char_ptr, char_ptr, ctypes.POINTER(size_type)
        ]
        library.codes_get_string.restype = int_type
        library.codes_set_string.argtypes = [
            void_ptr, char_ptr, char_ptr, ctypes.POINTER(size_type)
        ]
        library.codes_set_string.restype = int_type
        library.codes_get_message.argtypes = [
            void_ptr, ctypes.POINTER(void_ptr), ctypes.POINTER(size_type)
        ]
        library.codes_get_message.restype = int_type

    def _get_long(self, message_handle, key_name: str) -> int:
        output_value = ctypes.c_long()
        return_code = self.library.codes_get_long(
            message_handle, key_name.encode(), ctypes.byref(output_value)
        )
        if return_code != 0:
            raise RuntimeError(f"ecCodes get_long({key_name}) failed with rc={return_code}")
        return output_value.value

    def _set_long(self, message_handle, key_name: str, value: int) -> None:
        return_code = self.library.codes_set_long(message_handle, key_name.encode(), int(value))
        if return_code != 0:
            raise RuntimeError(f"ecCodes set_long({key_name}={value}) failed with rc={return_code}")

    def _get_double(self, message_handle, key_name: str) -> float:
        output_value = ctypes.c_double()
        return_code = self.library.codes_get_double(
            message_handle, key_name.encode(), ctypes.byref(output_value)
        )
        if return_code != 0:
            raise RuntimeError(f"ecCodes get_double({key_name}) failed with rc={return_code}")
        return output_value.value

    def _set_double(self, message_handle, key_name: str, value: float) -> None:
        return_code = self.library.codes_set_double(message_handle, key_name.encode(), float(value))
        if return_code != 0:
            raise RuntimeError(f"ecCodes set_double({key_name}={value}) failed with rc={return_code}")

    def _get_string(self, message_handle, key_name: str) -> str:
        string_buffer = ctypes.create_string_buffer(ECCODES_STRING_BUFFER_BYTES)
        buffer_length = ctypes.c_size_t(ECCODES_STRING_BUFFER_BYTES)
        return_code = self.library.codes_get_string(
            message_handle, key_name.encode(), string_buffer, ctypes.byref(buffer_length)
        )
        if return_code != 0:
            raise RuntimeError(f"ecCodes get_string({key_name}) failed with rc={return_code}")
        return string_buffer.value.decode("ascii", errors="replace")

    def _set_string(self, message_handle, key_name: str, value: str) -> None:
        encoded_bytes = value.encode("ascii")
        byte_length = ctypes.c_size_t(len(encoded_bytes))
        return_code = self.library.codes_set_string(
            message_handle, key_name.encode(), encoded_bytes, ctypes.byref(byte_length)
        )
        if return_code != 0:
            raise RuntimeError(f"ecCodes set_string({key_name}={value}) failed with rc={return_code}")

    def _get_double_array(self, message_handle, key_name: str) -> np.ndarray:
        element_count = ctypes.c_size_t()
        return_code = self.library.codes_get_size(
            message_handle, key_name.encode(), ctypes.byref(element_count)
        )
        if return_code != 0:
            raise RuntimeError(f"ecCodes get_size({key_name}) failed with rc={return_code}")
        values_array = np.empty(element_count.value, dtype=np.float64)
        return_code = self.library.codes_get_double_array(
            message_handle,
            key_name.encode(),
            values_array.ctypes.data_as(ctypes.POINTER(ctypes.c_double)),
            ctypes.byref(element_count),
        )
        if return_code != 0:
            raise RuntimeError(f"ecCodes get_double_array({key_name}) failed with rc={return_code}")
        return values_array

    def _set_double_array(self, message_handle, key_name: str, values_array: np.ndarray) -> None:
        contiguous_array = np.ascontiguousarray(values_array, dtype=np.float64)
        return_code = self.library.codes_set_double_array(
            message_handle,
            key_name.encode(),
            contiguous_array.ctypes.data_as(ctypes.POINTER(ctypes.c_double)),
            contiguous_array.size,
        )
        if return_code != 0:
            raise RuntimeError(f"ecCodes set_double_array({key_name}) failed with rc={return_code}")

    def _get_message_bytes(self, message_handle) -> bytes:
        message_pointer = ctypes.c_void_p()
        message_length = ctypes.c_size_t()
        return_code = self.library.codes_get_message(
            message_handle, ctypes.byref(message_pointer), ctypes.byref(message_length)
        )
        if return_code != 0:
            raise RuntimeError(f"ecCodes get_message failed with rc={return_code}")
        return ctypes.string_at(message_pointer.value, message_length.value)

    def _build_regular_latlon_crop_plan(
        self, message_handle, grid_columns: int, grid_rows: int
    ) -> Dict:
        # Read first/last grid corners and normalize longitude convention (0..360 vs -180..180)
        first_latitude  = self._get_double(message_handle, "latitudeOfFirstGridPointInDegrees")
        first_longitude = self._get_double(message_handle, "longitudeOfFirstGridPointInDegrees")
        last_latitude   = self._get_double(message_handle, "latitudeOfLastGridPointInDegrees")
        last_longitude  = self._get_double(message_handle, "longitudeOfLastGridPointInDegrees")

        uses_360_longitude = first_longitude > DEGREES_HALF_CIRCLE or last_longitude > DEGREES_HALF_CIRCLE
        query_min_lon = self.min_longitude + DEGREES_FULL_CIRCLE if uses_360_longitude else self.min_longitude
        query_max_lon = self.max_longitude + DEGREES_FULL_CIRCLE if uses_360_longitude else self.max_longitude

        # Slice row and column indices overlapping the target bounding box
        grid_latitudes  = np.linspace(first_latitude, last_latitude, grid_rows)
        grid_longitudes = np.linspace(first_longitude, last_longitude, grid_columns)
        matching_rows = np.where(
            (grid_latitudes >= self.min_latitude) & (grid_latitudes <= self.max_latitude)
        )[0]
        matching_cols = np.where(
            (grid_longitudes >= query_min_lon) & (grid_longitudes <= query_max_lon)
        )[0]
        if len(matching_rows) == 0 or len(matching_cols) == 0:
            raise RuntimeError("Empty intersection with regular_ll grid")

        row_start, row_end = int(matching_rows[0]), int(matching_rows[-1])
        col_start, col_end = int(matching_cols[0]), int(matching_cols[-1])
        return {
            "grid_type":       GRIB_GRID_TYPE_REGULAR_LL,
            "row_start":       row_start,
            "row_end":         row_end,
            "col_start":       col_start,
            "col_end":         col_end,
            "cropped_columns": col_end - col_start + 1,
            "cropped_rows":    row_end - row_start + 1,
            "first_latitude":  float(grid_latitudes[row_start]),
            "first_longitude": float(grid_longitudes[col_start]),
            "last_latitude":   float(grid_latitudes[row_end]),
            "last_longitude":  float(grid_longitudes[col_end]),
        }

    def _build_polar_stereographic_crop_plan(
        self,
        message_handle,
        raw_grib_bytes: bytes,
        grib_edition: int,
        grid_columns: int,
        grid_rows: int,
    ) -> Dict:
        original_first_lon = self._get_double(message_handle, "longitudeOfFirstGridPointInDegrees")
        j_scans_positively = self._get_long(message_handle, "jScansPositively")

        # Project dense perimeter of WGS84 bbox using GDAL/rasterio's native CRS for sub-meter match
        with MemoryFile(raw_grib_bytes) as memory_file:
            with memory_file.open() as dataset:
                native_crs = dataset.crs
                forward_affine = dataset.transform
                inverse_affine = ~forward_affine

                lon_samples = np.linspace(self.min_longitude, self.max_longitude, PERIMETER_SAMPLE_POINT_COUNT)
                lat_samples = np.linspace(self.min_latitude, self.max_latitude, PERIMETER_SAMPLE_POINT_COUNT)
                perimeter_lons = np.concatenate([
                    lon_samples, lon_samples,
                    np.full_like(lat_samples, self.min_longitude),
                    np.full_like(lat_samples, self.max_longitude),
                ])
                perimeter_lats = np.concatenate([
                    np.full_like(lon_samples, self.min_latitude),
                    np.full_like(lon_samples, self.max_latitude),
                    lat_samples, lat_samples,
                ])
                projected_xs, projected_ys = transform_coordinates(
                    WGS84_CRS_EPSG_STRING, native_crs, perimeter_lons.tolist(), perimeter_lats.tolist()
                )
                pixel_cols, pixel_rows = [], []
                for proj_x, proj_y in zip(projected_xs, projected_ys):
                    col_float, row_float = inverse_affine * (proj_x, proj_y)
                    pixel_cols.append(col_float)
                    pixel_rows.append(row_float)
                pixel_cols_array = np.asarray(pixel_cols)
                pixel_rows_array = np.asarray(pixel_rows)

                # Convert rasterio top-down rows into GRIB j-index orientation
                if j_scans_positively == GRIB_SCAN_POSITIVE_FLAG:
                    grib_row_indices = (grid_rows - 1) - pixel_rows_array
                else:
                    grib_row_indices = pixel_rows_array

                requested_col_start = max(0, int(np.floor(pixel_cols_array.min())) - POLAR_CROP_BORDER_CELLS)
                requested_col_end   = min(grid_columns - 1, int(np.ceil(pixel_cols_array.max())) + POLAR_CROP_BORDER_CELLS)
                requested_row_start = max(0, int(np.floor(grib_row_indices.min())) - POLAR_CROP_BORDER_CELLS)
                requested_row_end   = min(grid_rows - 1, int(np.ceil(grib_row_indices.max())) + POLAR_CROP_BORDER_CELLS)

                # For GRIB1 (millidegree corner precision), pick outward corner minimizing rounding error
                if grib_edition == GRIB_EDITION_ONE:
                    best_corner = None
                    search_row_min = max(0, requested_row_start - GRIB1_CORNER_SEARCH_CELLS)
                    search_col_min = max(0, requested_col_start - GRIB1_CORNER_SEARCH_CELLS)
                    for candidate_grib_row in range(search_row_min, requested_row_start + 1):
                        raster_row = (
                            (grid_rows - 1 - candidate_grib_row)
                            if j_scans_positively == GRIB_SCAN_POSITIVE_FLAG
                            else candidate_grib_row
                        )
                        for candidate_col in range(search_col_min, requested_col_start + 1):
                            center_x, center_y = forward_affine * (
                                candidate_col + PIXEL_CENTER_OFFSET,
                                raster_row + PIXEL_CENTER_OFFSET,
                            )
                            corner_lon_list, corner_lat_list = transform_coordinates(
                                native_crs, WGS84_CRS_EPSG_STRING, [center_x], [center_y]
                            )
                            corner_lon, corner_lat = corner_lon_list[0], corner_lat_list[0]
                            millidegree_error = (
                                abs(corner_lat - round(corner_lat, GRIB1_MILLIDEGREE_DECIMALS)) +
                                abs(corner_lon - round(corner_lon, GRIB1_MILLIDEGREE_DECIMALS))
                            )
                            if best_corner is None or millidegree_error < best_corner[0]:
                                best_corner = (
                                    millidegree_error,
                                    candidate_grib_row,
                                    candidate_col,
                                    corner_lat,
                                    corner_lon,
                                )
                    _, row_start, col_start, new_first_lat, new_first_lon = best_corner
                else:
                    row_start, col_start = requested_row_start, requested_col_start
                    raster_row = (
                        (grid_rows - 1 - row_start)
                        if j_scans_positively == GRIB_SCAN_POSITIVE_FLAG
                        else row_start
                    )
                    center_x, center_y = forward_affine * (
                        col_start + PIXEL_CENTER_OFFSET,
                        raster_row + PIXEL_CENTER_OFFSET,
                    )
                    corner_lon_list, corner_lat_list = transform_coordinates(
                        native_crs, WGS84_CRS_EPSG_STRING, [center_x], [center_y]
                    )
                    new_first_lat = float(corner_lat_list[0])
                    new_first_lon = float(corner_lon_list[0])

                # Match original GRIB longitude sign convention
                if original_first_lon < 0.0 and new_first_lon > DEGREES_HALF_CIRCLE:
                    new_first_lon -= DEGREES_FULL_CIRCLE
                elif original_first_lon >= 0.0 and new_first_lon < 0.0:
                    new_first_lon += DEGREES_FULL_CIRCLE

                return {
                    "grid_type":       GRIB_GRID_TYPE_POLAR_STEREO,
                    "row_start":       row_start,
                    "row_end":         requested_row_end,
                    "col_start":       col_start,
                    "col_end":         requested_col_end,
                    "cropped_columns": requested_col_end - col_start + 1,
                    "cropped_rows":    requested_row_end - row_start + 1,
                    "first_latitude":  float(new_first_lat),
                    "first_longitude": float(new_first_lon),
                }

    def crop(self, raw_grib_bytes: bytes) -> bytes:
        # Decode raw GRIB message into an ecCodes handle
        message_handle = self.library.codes_handle_new_from_message_copy(
            None, raw_grib_bytes, len(raw_grib_bytes)
        )
        if not message_handle:
            raise RuntimeError("Failed to decode GRIB message")

        try:
            grib_edition    = self._get_long(message_handle, "edition")
            grid_type       = self._get_string(message_handle, "gridType")
            grid_columns    = self._get_long(message_handle, "Ni")
            grid_rows       = self._get_long(message_handle, "Nj")
            first_latitude  = round(
                self._get_double(message_handle, "latitudeOfFirstGridPointInDegrees"),
                GRIB_SIGNATURE_COORD_DECIMALS,
            )
            first_longitude = round(
                self._get_double(message_handle, "longitudeOfFirstGridPointInDegrees"),
                GRIB_SIGNATURE_COORD_DECIMALS,
            )
            grid_signature = (
                grib_edition, grid_type, grid_columns, grid_rows, first_latitude, first_longitude
            )

            # Reuse cached index crop plan for identical grid geometries
            crop_plan = self._crop_plan_cache.get(grid_signature)
            if crop_plan is None:
                if grid_type == GRIB_GRID_TYPE_REGULAR_LL:
                    crop_plan = self._build_regular_latlon_crop_plan(
                        message_handle, grid_columns, grid_rows
                    )
                elif grid_type == GRIB_GRID_TYPE_POLAR_STEREO:
                    crop_plan = self._build_polar_stereographic_crop_plan(
                        message_handle, raw_grib_bytes, grib_edition, grid_columns, grid_rows
                    )
                else:
                    raise ValueError(f"Unsupported GRIB gridType: {grid_type}")
                self._crop_plan_cache[grid_signature] = crop_plan

            # Subset raster values and update GRIB grid header metadata
            full_grid = self._get_double_array(message_handle, "values").reshape((grid_rows, grid_columns))
            cropped_grid = full_grid[
                crop_plan["row_start"] : crop_plan["row_end"] + 1,
                crop_plan["col_start"] : crop_plan["col_end"] + 1,
            ]

            self._set_long(message_handle, "Ni", crop_plan["cropped_columns"])
            self._set_long(message_handle, "Nj", crop_plan["cropped_rows"])
            self._set_double(message_handle, "latitudeOfFirstGridPointInDegrees", crop_plan["first_latitude"])
            self._set_double(message_handle, "longitudeOfFirstGridPointInDegrees", crop_plan["first_longitude"])
            if grid_type == GRIB_GRID_TYPE_REGULAR_LL:
                self._set_double(message_handle, "latitudeOfLastGridPointInDegrees", crop_plan["last_latitude"])
                self._set_double(message_handle, "longitudeOfLastGridPointInDegrees", crop_plan["last_longitude"])

            # Pack constant fields with grid_simple to avoid invalid empty PNG Section 7
            flattened_values = cropped_grid.ravel()
            if flattened_values.size > 0 and float(flattened_values.min()) == float(flattened_values.max()):
                self._set_string(message_handle, "packingType", GRIB_SIMPLE_PACKING_TYPE)
                self._set_double_array(message_handle, "values", flattened_values)
            else:
                try:
                    self._set_double_array(message_handle, "values", flattened_values)
                except RuntimeError:
                    self._set_string(message_handle, "packingType", GRIB_SIMPLE_PACKING_TYPE)
                    self._set_double_array(message_handle, "values", flattened_values)

            return self._get_message_bytes(message_handle)
        finally:
            self.library.codes_handle_delete(message_handle)


# ---------------------------------------------------------------------------
# Encapsulated Per-Process Worker Runtime & Rate Limiter
# ---------------------------------------------------------------------------

class WorkerRuntime:
    """Encapsulates per-worker cropper, HTTP session, and cross-process throttling."""

    def __init__(
        self,
        min_longitude: float,
        max_longitude: float,
        min_latitude: float,
        max_latitude: float,
        rate_lock,
        next_allowed_timestamp,
        min_request_interval_seconds: float,
    ) -> None:
        self.cropper = EcCodesCropper(min_longitude, max_longitude, min_latitude, max_latitude)
        self.session = requests.Session()
        self.session.headers.update({"User-Agent": HTTP_USER_AGENT})
        http_adapter = requests.adapters.HTTPAdapter(
            pool_connections=HTTP_POOL_CONNECTIONS,
            pool_maxsize=HTTP_POOL_MAX_SIZE,
        )
        self.session.mount("https://", http_adapter)
        self.session.mount("http://", http_adapter)
        self.rate_lock = rate_lock
        self.next_allowed_timestamp = next_allowed_timestamp
        self.min_request_interval_seconds = min_request_interval_seconds

    def throttle_request(self) -> None:
        # Enforce minimum inter-request spacing shared across all worker processes
        if self.min_request_interval_seconds <= 0.0 or self.rate_lock is None:
            return
        with self.rate_lock:
            current_time = time.monotonic()
            wait_seconds = self.next_allowed_timestamp.value - current_time
            if wait_seconds > 0.0:
                time.sleep(wait_seconds)
                current_time = time.monotonic()
            self.next_allowed_timestamp.value = current_time + self.min_request_interval_seconds

    def bump_shared_backoff(self, extra_delay_seconds: float) -> None:
        # Push back the shared next-request timestamp after 429/5xx responses
        if self.rate_lock is None:
            time.sleep(extra_delay_seconds)
            return
        with self.rate_lock:
            target_timestamp = time.monotonic() + extra_delay_seconds
            if target_timestamp > self.next_allowed_timestamp.value:
                self.next_allowed_timestamp.value = target_timestamp

    def http_get_bytes(
        self,
        request_url: str,
        max_retries: int = HTTP_DEFAULT_MAX_RETRIES,
        timeout_seconds: int = HTTP_DEFAULT_TIMEOUT_SECONDS,
    ) -> Tuple[int, Optional[bytes], str]:
        # Fetch URL bytes with polite throttling and exponential backoff on 429/5xx
        last_error_message = ""
        for attempt_index in range(max_retries):
            self.throttle_request()
            try:
                http_response = self.session.get(request_url, timeout=timeout_seconds)
                if http_response.status_code == HTTP_STATUS_OK:
                    return HTTP_STATUS_OK, http_response.content, ""
                if http_response.status_code == HTTP_STATUS_NOT_FOUND:
                    return HTTP_STATUS_NOT_FOUND, None, str(HTTP_STATUS_NOT_FOUND)
                if http_response.status_code in HTTP_RETRYABLE_STATUS_CODES:
                    retry_after_header = http_response.headers.get("Retry-After")
                    delay_seconds = (
                        float(retry_after_header)
                        if (retry_after_header and retry_after_header.isdigit())
                        else min(HTTP_RETRY_BACKOFF_CAP_SEC, HTTP_RETRY_BACKOFF_BASE_SEC * (2 ** attempt_index))
                    )
                    self.bump_shared_backoff(delay_seconds)
                    time.sleep(delay_seconds)
                    last_error_message = f"HTTP {http_response.status_code}"
                    continue
                return http_response.status_code, None, f"HTTP {http_response.status_code}"
            except Exception as error_object:
                delay_seconds = min(HTTP_EXCEPTION_BACKOFF_CAP, HTTP_EXCEPTION_BACKOFF_BASE * (2 ** attempt_index))
                time.sleep(delay_seconds)
                last_error_message = str(error_object)
        return HTTP_STATUS_FAILED_TRANSPORT, None, last_error_message

    def fetch_and_crop_task(self, fetch_task: GribFetchTask) -> GribFetchOutcome:
        # Skip files already present and non-corrupt on disk
        destination_path = Path(fetch_task.output_path)
        if destination_path.exists() and destination_path.stat().st_size > MIN_VALID_GRIB_BYTES:
            return GribFetchOutcome(
                status=FetchStatus.CACHED_SKIP,
                output_path=fetch_task.output_path,
                byte_count=destination_path.stat().st_size,
                detail_message="",
            )

        # Download remote GRIB payload
        status_code, raw_payload, error_detail = self.http_get_bytes(fetch_task.source_url)
        if status_code == HTTP_STATUS_NOT_FOUND:
            return GribFetchOutcome(FetchStatus.MISSING_REMOTE, fetch_task.output_path, 0, fetch_task.source_url)
        if status_code != HTTP_STATUS_OK or raw_payload is None:
            return GribFetchOutcome(
                FetchStatus.FAILED, fetch_task.output_path, 0, f"{error_detail} | {fetch_task.source_url}"
            )

        # Decompress if gzipped, crop in memory, and write atomically
        try:
            grib_bytes = gzip.decompress(raw_payload) if fetch_task.is_gzipped else raw_payload
            cropped_bytes = self.cropper.crop(grib_bytes)
            write_bytes_atomic(destination_path, cropped_bytes)
            return GribFetchOutcome(FetchStatus.DOWNLOADED, fetch_task.output_path, len(cropped_bytes), "")
        except Exception as error_object:
            return GribFetchOutcome(
                FetchStatus.FAILED, fetch_task.output_path, 0, f"crop error: {error_object} | {fetch_task.source_url}"
            )


_ACTIVE_WORKER_RUNTIME: Optional[WorkerRuntime] = None


def _initialize_worker_process(
    min_longitude: float,
    max_longitude: float,
    min_latitude: float,
    max_latitude: float,
    rate_lock,
    next_allowed_timestamp,
    min_request_interval_seconds: float,
) -> None:
    global _ACTIVE_WORKER_RUNTIME
    _ACTIVE_WORKER_RUNTIME = WorkerRuntime(
        min_longitude=min_longitude,
        max_longitude=max_longitude,
        min_latitude=min_latitude,
        max_latitude=max_latitude,
        rate_lock=rate_lock,
        next_allowed_timestamp=next_allowed_timestamp,
        min_request_interval_seconds=min_request_interval_seconds,
    )


def write_bytes_atomic(destination_path: Path, payload_bytes: bytes) -> None:
    # Write payload to a PID-scoped temporary file before atomic rename
    destination_path.parent.mkdir(parents=True, exist_ok=True)
    temporary_path = destination_path.with_name(f".{destination_path.name}.{os.getpid()}.tmp")
    with open(temporary_path, "wb") as output_handle:
        output_handle.write(payload_bytes)
    os.replace(temporary_path, destination_path)


def iterate_inclusive_dates(
    start_date: datetime_module.date, end_date: datetime_module.date
) -> Iterable[datetime_module.date]:
    current_date = start_date
    while current_date <= end_date:
        yield current_date
        current_date += datetime_module.timedelta(days=1)


def select_one_mrms_key_per_hour(candidate_keys: List[str]) -> Dict[str, str]:
    # Keep at most one MRMS file per hour, preferring exact top-of-hour HH0000 stamps
    selected_by_hour: Dict[str, str] = {}
    for candidate_key in sorted(candidate_keys):
        filename = candidate_key.rsplit("/", 1)[-1]
        timestamp_match = MRMS_FILENAME_TIMESTAMP_REGEX.search(filename)
        if not timestamp_match:
            continue
        hour_string = timestamp_match.group(2)
        if hour_string not in selected_by_hour or filename.endswith(f"-{hour_string}0000.grib2.gz"):
            selected_by_hour[hour_string] = candidate_key
    return selected_by_hour


def check_cached_complete_day(day_directory: Path, date_compact: str) -> Optional[Dict]:
    # Short-circuit remote listing when all 24 valid hourly files already exist on disk
    if not day_directory.exists():
        return None
    existing_files = list(day_directory.glob(f"*_{date_compact}-*.grib2"))
    if len(existing_files) >= HOURS_PER_COMPLETE_DAY and all(
        file_path.stat().st_size > MIN_VALID_GRIB_BYTES for file_path in existing_files
    ):
        return {
            FetchStatus.DOWNLOADED.value:     0,
            FetchStatus.CACHED_SKIP.value:    len(existing_files),
            FetchStatus.MISSING_REMOTE.value: 0,
            FetchStatus.FAILED.value:         0,
            "bytes":  sum(file_path.stat().st_size for file_path in existing_files),
            "errors": [],
        }
    return None


def _worker_fetch_single_file(fetch_task: GribFetchTask) -> GribFetchOutcome:
    assert _ACTIVE_WORKER_RUNTIME is not None
    return _ACTIVE_WORKER_RUNTIME.fetch_and_crop_task(fetch_task)


def _list_aws_s3_day_keys(target_date: datetime_module.date, http_session: requests.Session) -> List[str]:
    prefix = f"{AWS_MRMS_PRODUCT_PREFIX}/{target_date:%Y%m%d}/"
    list_url = (
        f"{AWS_MRMS_BASE_URL}/?list-type=2"
        f"&prefix={urllib.parse.quote(prefix)}&max-keys={AWS_S3_LIST_MAX_KEYS}"
    )
    for attempt_index in range(AWS_S3_LIST_MAX_ATTEMPTS):
        try:
            http_response = http_session.get(list_url, timeout=AWS_S3_LIST_TIMEOUT_SECONDS)
            if http_response.status_code == HTTP_STATUS_OK:
                xml_root = xml_element_tree.fromstring(http_response.content)
                return [
                    element.text
                    for element in xml_root.findall(".//s3:Contents/s3:Key", AWS_S3_XML_NAMESPACE)
                    if element.text and element.text.endswith(".grib2.gz")
                ]
            time.sleep(AWS_S3_LIST_BACKOFF_BASE_SEC * (2 ** attempt_index))
        except Exception:
            time.sleep(AWS_S3_LIST_BACKOFF_BASE_SEC * (2 ** attempt_index))
    return []


def _worker_process_mrms_aws_day(day_iso_string: str, output_root_string: str) -> Dict:
    assert _ACTIVE_WORKER_RUNTIME is not None
    target_date = datetime_module.date.fromisoformat(day_iso_string)
    date_compact = target_date.strftime("%Y%m%d")
    day_directory = Path(output_root_string) / MRMS_AWS_SUBDIRECTORY / f"{target_date:%Y}" / f"{target_date:%m}"

    cached_summary = check_cached_complete_day(day_directory, date_compact)
    if cached_summary is not None:
        return cached_summary

    day_keys = _list_aws_s3_day_keys(target_date, _ACTIVE_WORKER_RUNTIME.session)
    if not day_keys:
        return {
            FetchStatus.DOWNLOADED.value: 0,
            FetchStatus.CACHED_SKIP.value: 0,
            FetchStatus.MISSING_REMOTE.value: 1,
            FetchStatus.FAILED.value: 0,
            "bytes": 0,
            "errors": [f"empty S3 prefix {day_iso_string}"],
        }

    selected_by_hour = select_one_mrms_key_per_hour(day_keys)
    day_totals = {
        FetchStatus.DOWNLOADED.value: 0,
        FetchStatus.CACHED_SKIP.value: 0,
        FetchStatus.MISSING_REMOTE.value: 0,
        FetchStatus.FAILED.value: 0,
        "bytes": 0,
        "errors": [],
    }
    for hour_string in sorted(selected_by_hour.keys()):
        object_key = selected_by_hour[hour_string]
        grib_filename = object_key.rsplit("/", 1)[-1][:-GZIP_SUFFIX_CHARACTER_COUNT]
        outcome = _ACTIVE_WORKER_RUNTIME.fetch_and_crop_task(
            GribFetchTask(
                source_url=f"{AWS_MRMS_BASE_URL}/{object_key}",
                output_path=str(day_directory / grib_filename),
                is_gzipped=True,
            )
        )
        day_totals[outcome.status.value] += 1
        day_totals["bytes"] += outcome.byte_count
        if outcome.status in (FetchStatus.FAILED, FetchStatus.MISSING_REMOTE):
            day_totals["errors"].append(outcome.detail_message)
    return day_totals


def _worker_process_mrms_iem_day(day_iso_string: str, output_root_string: str) -> Dict:
    assert _ACTIVE_WORKER_RUNTIME is not None
    target_date = datetime_module.date.fromisoformat(day_iso_string)
    date_compact = target_date.strftime("%Y%m%d")
    day_directory = Path(output_root_string) / MRMS_IEM_SUBDIRECTORY / f"{target_date:%Y}" / f"{target_date:%m}"

    cached_summary = check_cached_complete_day(day_directory, date_compact)
    if cached_summary is not None:
        return cached_summary

    directory_url = f"{IEM_MRMS_BASE_URL}/{target_date:%Y/%m/%d}/mrms/ncep/GaugeCorr_QPE_01H/"
    status_code, html_bytes, error_detail = _ACTIVE_WORKER_RUNTIME.http_get_bytes(directory_url)
    if status_code == HTTP_STATUS_NOT_FOUND:
        return {
            FetchStatus.DOWNLOADED.value: 0, FetchStatus.CACHED_SKIP.value: 0,
            FetchStatus.MISSING_REMOTE.value: 1, FetchStatus.FAILED.value: 0,
            "bytes": 0, "errors": [f"404 dir {directory_url}"],
        }
    if status_code != HTTP_STATUS_OK or html_bytes is None:
        return {
            FetchStatus.DOWNLOADED.value: 0, FetchStatus.CACHED_SKIP.value: 0,
            FetchStatus.MISSING_REMOTE.value: 0, FetchStatus.FAILED.value: 1,
            "bytes": 0, "errors": [f"{error_detail} dir {directory_url}"],
        }

    html_text = html_bytes.decode("utf-8", errors="ignore")
    candidate_filenames = sorted(set(HTML_GRIB_GZ_HREF_REGEX.findall(html_text)))
    if not candidate_filenames:
        return {
            FetchStatus.DOWNLOADED.value: 0, FetchStatus.CACHED_SKIP.value: 0,
            FetchStatus.MISSING_REMOTE.value: 1, FetchStatus.FAILED.value: 0,
            "bytes": 0, "errors": [f"no grib2.gz in {directory_url}"],
        }

    selected_by_hour = select_one_mrms_key_per_hour(candidate_filenames)
    day_totals = {
        FetchStatus.DOWNLOADED.value: 0,
        FetchStatus.CACHED_SKIP.value: 0,
        FetchStatus.MISSING_REMOTE.value: 0,
        FetchStatus.FAILED.value: 0,
        "bytes": 0,
        "errors": [],
    }
    for hour_string in sorted(selected_by_hour.keys()):
        gz_filename = selected_by_hour[hour_string]
        grib_filename = gz_filename[:-GZIP_SUFFIX_CHARACTER_COUNT]
        outcome = _ACTIVE_WORKER_RUNTIME.fetch_and_crop_task(
            GribFetchTask(
                source_url=directory_url + gz_filename,
                output_path=str(day_directory / grib_filename),
                is_gzipped=True,
            )
        )
        day_totals[outcome.status.value] += 1
        day_totals["bytes"] += outcome.byte_count
        if outcome.status in (FetchStatus.FAILED, FetchStatus.MISSING_REMOTE):
            day_totals["errors"].append(outcome.detail_message)
    return day_totals


# ---------------------------------------------------------------------------
# Standardized `RadarDatasetClient` Base Class & Concrete Clients
# ---------------------------------------------------------------------------

class RadarDatasetClient(abc.ABC):
    """Standardized interface for yearly radar precipitation download clients."""

    dataset_key: str
    subdirectory_name: str
    default_start_date: datetime_module.date
    default_end_date: Optional[datetime_module.date] = None

    def resolve_date_window(
        self,
        start_override: Optional[datetime_module.date],
        end_date: datetime_module.date,
    ) -> Tuple[datetime_module.date, datetime_module.date]:
        effective_start = max(self.default_start_date, start_override) if start_override else self.default_start_date
        effective_end = min(self.default_end_date, end_date) if self.default_end_date else end_date
        return effective_start, effective_end

    def write_year_manifest(
        self,
        output_root: Path,
        calendar_year: int,
        totals: Dict[str, int],
        error_notes: List[str],
    ) -> None:
        dataset_directory = output_root / self.subdirectory_name
        dataset_directory.mkdir(parents=True, exist_ok=True)
        manifest_record = {
            "year":          calendar_year,
            "timestamp_utc": datetime_module.datetime.now(datetime_module.timezone.utc).isoformat(),
            "bbox": [
                BBOX_MIN_LONGITUDE_DEGREES,
                BBOX_MIN_LATITUDE_DEGREES,
                BBOX_MAX_LONGITUDE_DEGREES,
                BBOX_MAX_LATITUDE_DEGREES,
            ],
            **totals,
            "n_notes":      len(error_notes),
            "notes_sample": error_notes[:MANIFEST_MAX_NOTE_SAMPLES],
        }
        manifest_path = dataset_directory / f"_manifest_{calendar_year:04d}.json"
        manifest_path.write_text(
            json.dumps(manifest_record, indent=MANIFEST_JSON_INDENT_SPACES) + "\n"
        )

    def _run_day_worker_pool(
        self,
        calendar_year: int,
        start_date: datetime_module.date,
        end_date: datetime_module.date,
        output_root: Path,
        worker_count: int,
        day_worker_function: Callable[[str, str], Dict],
        log_interval_days: int,
        min_request_interval_seconds: float,
    ) -> Dict[str, int]:
        year_start = max(start_date, datetime_module.date(calendar_year, 1, 1))
        year_end   = min(end_date, datetime_module.date(calendar_year, 12, 31))
        day_iso_list = [day.isoformat() for day in iterate_inclusive_dates(year_start, year_end)]

        batch_start_time = time.monotonic()
        totals = {
            FetchStatus.DOWNLOADED.value:     0,
            FetchStatus.CACHED_SKIP.value:    0,
            FetchStatus.MISSING_REMOTE.value: 0,
            FetchStatus.FAILED.value:         0,
            "bytes": 0,
        }
        error_notes: List[str] = []

        # Create cross-process rate limiter only when throttling is requested
        rate_lock = None
        next_allowed_timestamp = None
        if min_request_interval_seconds > 0.0:
            manager = multiprocessing_module.Manager()
            rate_lock = manager.Lock()
            next_allowed_timestamp = manager.Value("d", 0.0)

        with ProcessPoolExecutor(
            max_workers=worker_count,
            initializer=_initialize_worker_process,
            initargs=(
                BBOX_MIN_LONGITUDE_DEGREES,
                BBOX_MAX_LONGITUDE_DEGREES,
                BBOX_MIN_LATITUDE_DEGREES,
                BBOX_MAX_LATITUDE_DEGREES,
                rate_lock,
                next_allowed_timestamp,
                min_request_interval_seconds,
            ),
        ) as executor:
            futures = [
                executor.submit(day_worker_function, day_iso, str(output_root))
                for day_iso in day_iso_list
            ]
            completed_days = 0
            for completed_future in as_completed(futures):
                day_result = completed_future.result()
                completed_days += 1
                for counter_key in (
                    FetchStatus.DOWNLOADED.value,
                    FetchStatus.CACHED_SKIP.value,
                    FetchStatus.MISSING_REMOTE.value,
                    FetchStatus.FAILED.value,
                    "bytes",
                ):
                    totals[counter_key] += day_result[counter_key]
                error_notes.extend(day_result["errors"])

                if completed_days % log_interval_days == 0 or completed_days == len(day_iso_list):
                    elapsed_seconds = time.monotonic() - batch_start_time
                    print(
                        f"[{self.subdirectory_name} {calendar_year}] {completed_days}/{len(day_iso_list)} days | "
                        f"ok={totals['ok']} skip={totals['skip']} miss={totals['missing']} err={totals['err']} | "
                        f"{totals['bytes'] / BYTES_PER_MEGABYTE:.1f} MB | {elapsed_seconds:.1f}s",
                        flush=True,
                    )

        self.write_year_manifest(output_root, calendar_year, totals, error_notes)
        return totals

    @abc.abstractmethod
    def process_year(
        self,
        calendar_year: int,
        start_date: datetime_module.date,
        end_date: datetime_module.date,
        output_root: Path,
        aws_worker_count: int,
        iem_worker_count: int,
        iem_requests_per_second: float,
    ) -> Dict[str, int]:
        """Download and crop one calendar year of radar precipitation files."""


class StageFourIemClient(RadarDatasetClient):
    """NCEP Stage IV 24h precipitation archive via Iowa Environmental Mesonet."""

    dataset_key        = "stage4"
    subdirectory_name  = STAGE_FOUR_SUBDIRECTORY
    default_start_date = STAGE_FOUR_START_DATE

    def process_year(
        self,
        calendar_year: int,
        start_date: datetime_module.date,
        end_date: datetime_module.date,
        output_root: Path,
        aws_worker_count: int,
        iem_worker_count: int,
        iem_requests_per_second: float,
    ) -> Dict[str, int]:
        year_start = max(start_date, datetime_module.date(calendar_year, 1, 1))
        year_end   = min(end_date, datetime_module.date(calendar_year, 12, 31))

        # Build one daily 12Z 24h Stage IV task per calendar day
        fetch_tasks: List[GribFetchTask] = []
        for target_date in iterate_inclusive_dates(year_start, year_end):
            date_compact = target_date.strftime("%Y%m%d")
            source_url = (
                f"{IEM_STAGE_FOUR_BASE_URL}/{target_date:%Y/%m/%d}/stage4/"
                f"ST4.{date_compact}12.24h.grib"
            )
            output_path = (
                output_root / self.subdirectory_name / f"{calendar_year:04d}" / f"ST4.{date_compact}12.24h.grib"
            )
            fetch_tasks.append(GribFetchTask(source_url=source_url, output_path=str(output_path), is_gzipped=False))

        min_interval = (1.0 / iem_requests_per_second) if iem_requests_per_second > 0.0 else 0.0
        batch_start_time = time.monotonic()
        totals = {
            FetchStatus.DOWNLOADED.value:     0,
            FetchStatus.CACHED_SKIP.value:    0,
            FetchStatus.MISSING_REMOTE.value: 0,
            FetchStatus.FAILED.value:         0,
            "bytes": 0,
        }
        error_notes: List[str] = []

        manager = multiprocessing_module.Manager()
        rate_lock = manager.Lock()
        next_allowed_timestamp = manager.Value("d", 0.0)

        with ProcessPoolExecutor(
            max_workers=iem_worker_count,
            initializer=_initialize_worker_process,
            initargs=(
                BBOX_MIN_LONGITUDE_DEGREES,
                BBOX_MAX_LONGITUDE_DEGREES,
                BBOX_MIN_LATITUDE_DEGREES,
                BBOX_MAX_LATITUDE_DEGREES,
                rate_lock,
                next_allowed_timestamp,
                min_interval,
            ),
        ) as executor:
            futures = [executor.submit(_worker_fetch_single_file, task) for task in fetch_tasks]
            completed_count = 0
            for completed_future in as_completed(futures):
                outcome = completed_future.result()
                completed_count += 1
                totals[outcome.status.value] += 1
                totals["bytes"] += outcome.byte_count
                if outcome.status in (FetchStatus.FAILED, FetchStatus.MISSING_REMOTE):
                    error_notes.append(f"{outcome.status.value}: {outcome.detail_message}")
                if completed_count % STAGE_FOUR_LOG_INTERVAL_FILES == 0 or completed_count == len(fetch_tasks):
                    elapsed_seconds = time.monotonic() - batch_start_time
                    print(
                        f"[{self.subdirectory_name} {calendar_year}] {completed_count}/{len(fetch_tasks)} | "
                        f"ok={totals['ok']} skip={totals['skip']} miss={totals['missing']} err={totals['err']} | "
                        f"{totals['bytes'] / BYTES_PER_MEGABYTE:.1f} MB | {elapsed_seconds:.1f}s",
                        flush=True,
                    )

        self.write_year_manifest(output_root, calendar_year, totals, error_notes)
        return totals


class MrmsAwsClient(RadarDatasetClient):
    """NOAA MRMS MultiSensor_QPE_01H_Pass2 hourly archive via AWS S3."""

    dataset_key        = "mrms_s3"
    subdirectory_name  = MRMS_AWS_SUBDIRECTORY
    default_start_date = MRMS_AWS_START_DATE

    def process_year(
        self,
        calendar_year: int,
        start_date: datetime_module.date,
        end_date: datetime_module.date,
        output_root: Path,
        aws_worker_count: int,
        iem_worker_count: int,
        iem_requests_per_second: float,
    ) -> Dict[str, int]:
        return self._run_day_worker_pool(
            calendar_year=calendar_year,
            start_date=start_date,
            end_date=end_date,
            output_root=output_root,
            worker_count=aws_worker_count,
            day_worker_function=_worker_process_mrms_aws_day,
            log_interval_days=MRMS_AWS_LOG_INTERVAL_DAYS,
            min_request_interval_seconds=0.0,
        )


class MrmsIemClient(RadarDatasetClient):
    """NOAA MRMS GaugeCorr_QPE_01H historical archive via IEM MTArchive."""

    dataset_key        = "mrms_iem"
    subdirectory_name  = MRMS_IEM_SUBDIRECTORY
    default_start_date = MRMS_IEM_START_DATE
    default_end_date   = MRMS_IEM_END_DATE

    def process_year(
        self,
        calendar_year: int,
        start_date: datetime_module.date,
        end_date: datetime_module.date,
        output_root: Path,
        aws_worker_count: int,
        iem_worker_count: int,
        iem_requests_per_second: float,
    ) -> Dict[str, int]:
        min_interval = (1.0 / iem_requests_per_second) if iem_requests_per_second > 0.0 else 0.0
        return self._run_day_worker_pool(
            calendar_year=calendar_year,
            start_date=start_date,
            end_date=end_date,
            output_root=output_root,
            worker_count=iem_worker_count,
            day_worker_function=_worker_process_mrms_iem_day,
            log_interval_days=MRMS_IEM_LOG_INTERVAL_DAYS,
            min_request_interval_seconds=min_interval,
        )


RADAR_CLIENT_REGISTRY: Dict[str, RadarDatasetClient] = {
    StageFourIemClient.dataset_key: StageFourIemClient(),
    MrmsAwsClient.dataset_key:      MrmsAwsClient(),
    MrmsIemClient.dataset_key:      MrmsIemClient(),
}


# ---------------------------------------------------------------------------
# Google Drive Incremental Yearly .tar.zst Backup Client
# ---------------------------------------------------------------------------

def run_gdrive_cli(
    cli_arguments: List[str], max_retries: int = GDRIVE_CLI_MAX_RETRIES
) -> subprocess.CompletedProcess:
    last_error_detail = ""
    for attempt_index in range(max_retries):
        process_result = subprocess.run(["gdrive", *cli_arguments], capture_output=True, text=True)
        if process_result.returncode == 0:
            return process_result
        last_error_detail = f"rc={process_result.returncode} stderr={process_result.stderr.strip()!r}"
        delay_seconds = min(GDRIVE_RETRY_BACKOFF_CAP_SEC, GDRIVE_RETRY_BACKOFF_BASE_SEC * (2 ** attempt_index))
        print(
            f"[drive] retry {attempt_index + 1}/{max_retries} in {delay_seconds:.0f}s after error: {last_error_detail}",
            flush=True,
        )
        time.sleep(delay_seconds)
    raise RuntimeError(f"gdrive {' '.join(cli_arguments)} failed after {max_retries} retries: {last_error_detail}")


def ensure_gdrive_subfolder(parent_folder_id: str, subfolder_name: str) -> str:
    list_result = run_gdrive_cli(["readonly", "ls", parent_folder_id, "--max", "0", "--json"])
    parsed_items = json.loads(list_result.stdout) if list_result.stdout.strip() else []
    if isinstance(parsed_items, dict):
        parsed_items = parsed_items.get("files", parsed_items.get("items", []))
    for drive_entry in parsed_items:
        if drive_entry.get("name") == subfolder_name and "folder" in str(drive_entry.get("mimeType", "")):
            return drive_entry["id"]

    mkdir_result = run_gdrive_cli(["mutate", "mkdir", subfolder_name, "--parent", parent_folder_id, "--json"])
    stdout_text = mkdir_result.stdout.strip()
    if stdout_text.startswith("{"):
        return json.loads(stdout_text)["id"]
    id_match = GDRIVE_FOLDER_ID_REGEX.search(stdout_text)
    if id_match:
        return id_match.group(1)
    raise RuntimeError(f"Could not parse Drive folder ID from: {stdout_text}")


def list_gdrive_folder_files(folder_id: str) -> Dict[str, Tuple[str, int]]:
    list_result = run_gdrive_cli(["readonly", "ls", folder_id, "--max", "0", "--json"])
    parsed_items = json.loads(list_result.stdout) if list_result.stdout.strip() else []
    if isinstance(parsed_items, dict):
        parsed_items = parsed_items.get("files", parsed_items.get("items", []))
    files_by_name: Dict[str, Tuple[str, int]] = {}
    for drive_entry in parsed_items:
        entry_name = drive_entry.get("name")
        entry_id   = drive_entry.get("id")
        entry_size = drive_entry.get("size")
        if entry_name and entry_id:
            files_by_name[entry_name] = (
                str(entry_id),
                int(entry_size) if entry_size is not None else UNKNOWN_REMOTE_FILE_SIZE,
            )
    return files_by_name


def backup_year_to_drive(
    dataset_subdirectory: str,
    calendar_year: int,
    output_root: Path,
    drive_folder_id: str,
    force_upload: bool = False,
) -> None:
    year_directory = output_root / dataset_subdirectory / f"{calendar_year:04d}"
    if not year_directory.exists():
        print(f"[drive] skip {dataset_subdirectory}/{calendar_year}: directory missing", flush=True)
        return
    file_count = sum(
        1 for entry in year_directory.rglob("*") if entry.is_file() and not entry.name.startswith(".")
    )
    if file_count == 0:
        print(f"[drive] skip {dataset_subdirectory}/{calendar_year}: 0 files", flush=True)
        return

    archive_filename = f"open-ppr-tile_{dataset_subdirectory}_{calendar_year:04d}.tar.zst"
    remote_files = list_gdrive_folder_files(drive_folder_id)
    existing_remote = remote_files.get(archive_filename)
    if not force_upload and existing_remote is not None and existing_remote[1] > 0:
        print(
            f"[drive] already backed up {archive_filename} ({existing_remote[1] / BYTES_PER_MEGABYTE:.1f} MB)",
            flush=True,
        )
        return

    # Compress the finished year directory to a temporary .tar.zst and verify upload size
    with tempfile.TemporaryDirectory(prefix="radar_zst_") as temporary_dir:
        archive_path = Path(temporary_dir) / archive_filename
        compress_start_time = time.monotonic()
        tar_command = (
            f"tar -C {shlex.quote(str(output_root / dataset_subdirectory))} -cf - {calendar_year:04d} "
            f"| zstd -T0 -{ZSTD_COMPRESSION_LEVEL} -q -o {shlex.quote(str(archive_path))}"
        )
        subprocess.run(["bash", "-lc", tar_command], check=True)
        local_archive_bytes = archive_path.stat().st_size
        print(
            f"[drive] archived {archive_filename} ({file_count} files -> "
            f"{local_archive_bytes / BYTES_PER_MEGABYTE:.1f} MB in {time.monotonic() - compress_start_time:.1f}s); uploading...",
            flush=True,
        )

        upload_start_time = time.monotonic()
        if existing_remote is not None:
            run_gdrive_cli(["mutate", "update", existing_remote[0], str(archive_path)])
        else:
            run_gdrive_cli(["mutate", "upload", str(archive_path), "--parent", drive_folder_id])

        verified_files = list_gdrive_folder_files(drive_folder_id)
        remote_archive_bytes = verified_files[archive_filename][1] if archive_filename in verified_files else None
        if remote_archive_bytes != local_archive_bytes:
            raise RuntimeError(
                f"Drive verification mismatch for {archive_filename}: "
                f"local={local_archive_bytes}, remote={remote_archive_bytes}"
            )
        print(
            f"[drive] verified {archive_filename} ({local_archive_bytes / BYTES_PER_MEGABYTE:.1f} MB) "
            f"in {time.monotonic() - upload_start_time:.1f}s",
            flush=True,
        )


# ---------------------------------------------------------------------------
# CLI Entrypoint
# ---------------------------------------------------------------------------

def parse_cli_arguments() -> argparse.Namespace:
    dataset_choices = list(RADAR_CLIENT_REGISTRY.keys())
    argument_parser = argparse.ArgumentParser(
        description="Streaming NOAA Stage IV + MRMS cropped GRIB precipitation client"
    )
    argument_parser.add_argument(
        "--datasets",
        nargs="+",
        choices=dataset_choices,
        default=dataset_choices,
        help="Datasets to fetch (default: all three)",
    )
    argument_parser.add_argument("--out-dir", type=Path, default=DEFAULT_OUTPUT_DIRECTORY)
    argument_parser.add_argument("--start-year", type=int, default=None, help="Optional override start year")
    argument_parser.add_argument("--start-date", type=str, default=None, help="Optional override start date YYYY-MM-DD")
    argument_parser.add_argument(
        "--end-date", type=str, default=DEFAULT_END_DATE.isoformat(), help="Inclusive end date YYYY-MM-DD"
    )
    argument_parser.add_argument(
        "--workers", type=int, default=DEFAULT_AWS_WORKER_COUNT,
        help="Worker processes for S3 (IEM capped at --iem-workers)",
    )
    argument_parser.add_argument(
        "--iem-workers", type=int, default=DEFAULT_IEM_WORKER_COUNT,
        help="Worker processes for IEM endpoints (respects 429 limits)",
    )
    argument_parser.add_argument(
        "--iem-rps", type=float, default=DEFAULT_IEM_REQUESTS_PER_SEC,
        help="Max requests/sec across IEM workers",
    )
    argument_parser.add_argument(
        "--backup-drive", action="store_true", help="Archive each finished year (.tar.zst) to Google Drive"
    )
    argument_parser.add_argument(
        "--backup-only", action="store_true", help="Skip downloading; only archive/upload completed years"
    )
    argument_parser.add_argument(
        "--force-backup", action="store_true", help="Re-upload yearly archives even if present on Drive"
    )
    argument_parser.add_argument("--drive-parent-id", type=str, default=DEFAULT_GDRIVE_PARENT_ID)
    argument_parser.add_argument("--drive-subfolder", type=str, default=DEFAULT_GDRIVE_SUBFOLDER)
    return argument_parser.parse_args()


def main() -> int:
    cli_args = parse_cli_arguments()
    end_date = datetime_module.date.fromisoformat(cli_args.end_date)
    cli_args.out_dir.mkdir(parents=True, exist_ok=True)

    drive_folder_id: Optional[str] = None
    if cli_args.backup_drive or cli_args.backup_only:
        drive_folder_id = ensure_gdrive_subfolder(cli_args.drive_parent_id, cli_args.drive_subfolder)
        print(f"[drive] Target Drive folder '{cli_args.drive_subfolder}' ID = {drive_folder_id}", flush=True)

    start_override = (
        datetime_module.date.fromisoformat(cli_args.start_date)
        if cli_args.start_date
        else (datetime_module.date(cli_args.start_year, 1, 1) if cli_args.start_year else None)
    )

    # Dispatch uniformly across registered RadarDatasetClient instances
    for dataset_key in cli_args.datasets:
        dataset_client = RADAR_CLIENT_REGISTRY[dataset_key]
        dataset_start_date, dataset_end_date = dataset_client.resolve_date_window(start_override, end_date)
        target_years = list(range(dataset_start_date.year, dataset_end_date.year + 1))

        for calendar_year in target_years:
            if not cli_args.backup_only:
                dataset_client.process_year(
                    calendar_year=calendar_year,
                    start_date=dataset_start_date,
                    end_date=dataset_end_date,
                    output_root=cli_args.out_dir,
                    aws_worker_count=cli_args.workers,
                    iem_worker_count=cli_args.iem_workers,
                    iem_requests_per_second=cli_args.iem_rps,
                )
            if drive_folder_id:
                backup_year_to_drive(
                    dataset_subdirectory=dataset_client.subdirectory_name,
                    calendar_year=calendar_year,
                    output_root=cli_args.out_dir,
                    drive_folder_id=drive_folder_id,
                    force_upload=cli_args.force_backup,
                )

    print("ALL DONE.", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
