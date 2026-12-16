#!/usr/bin/env python3
"""Streaming radar-gauge precipitation fetcher & lossless native GRIB cropper.

Downloads operational NOAA Stage IV (4 km daily 24h) and NOAA MRMS (1 km hourly
01h) precipitation archives, crops each GRIB1/GRIB2 file *immediately in memory*
to a generously buffered Prairie Pothole Region (5-state ND/SD/MN/IA/MT) box
while preserving the exact native GRIB1/GRIB2 format and pixel grid, and backs
up completed yearly archives (.tar.zst) to Google Drive.

Datasets & Date Ranges (through 2026-12-01 by default):
  1. stage4    : NCEP Stage IV 24h (~4 km HRAP polar stereographic, GRIB1/GRIB2)
                 2002-01-01 .. end_date  (IEM archive)
  2. mrms_s3   : NOAA MRMS MultiSensor_QPE_01H_Pass2 (~1 km regular_ll, GRIB2)
                 2020-10-14 .. end_date  (AWS S3 noaa-mrms-pds, no auth)
  3. mrms_iem  : NOAA MRMS GaugeCorr_QPE_01H (~1 km regular_ll, GRIB2)
                 2015-05-01 .. 2020-10-13 (IEM MTArchive)

Buffered PPR Bounding Box (undercropped ~2 deg / ~200 km around 5-state PLSS):
  lon in [-118.5, -87.0], lat in [37.5, 52.0]

Dependencies:
  - Python 3 with numpy, requests, rasterio (e.g. ppr-drainage/.venv/bin/python)
  - Homebrew eccodes (/opt/homebrew/lib/libeccodes.dylib)
  - zstd & gdrive CLI (only for --backup-drive)

Usage examples:
  python src/clients/radar_precip.py --datasets stage4 --workers 3 --backup-drive
  python src/clients/radar_precip.py --datasets mrms_s3 --workers 8 --backup-drive
  python src/clients/radar_precip.py --datasets mrms_iem --workers 2 --iem-rps 2.5 --backup-drive
  python src/clients/radar_precip.py --datasets stage4 mrms_s3 mrms_iem --backup-drive
"""

from __future__ import annotations

import argparse
import ctypes
import datetime as dt
import gzip
import json
import multiprocessing as mp
import os
import re
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.parse
import xml.etree.ElementTree as ET
from concurrent.futures import ProcessPoolExecutor, as_completed
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np
import rasterio
from rasterio.io import MemoryFile
from rasterio.warp import transform
import requests

# ---------------------------------------------------------------------------
# Configuration constants
# ---------------------------------------------------------------------------

# Generously buffered bounding box around 5-state (ND, SD, MN, IA, MT) PLSS
# quarters ([-116.36, -89.26] x [39.22, 50.27]) with ~2 deg (~200 km) buffer.
LON_MIN = -118.5
LON_MAX = -87.0
LAT_MIN = 37.5
LAT_MAX = 52.0

DEFAULT_OUT_DIR = Path(__file__).resolve().parents[2] / "data" / "radar_precip"
DEFAULT_END_DATE = dt.date(2026, 12, 1)

STAGE4_START = dt.date(2002, 1, 1)
MRMS_IEM_START = dt.date(2015, 5, 1)
MRMS_IEM_END = dt.date(2020, 10, 13)
MRMS_S3_START = dt.date(2020, 10, 14)

USER_AGENT = "open-ppr-tile-research/1.0 (hydrology-radar-precip-fetcher)"

IEM_ST4_BASE = "https://mesonet.agron.iastate.edu/archive/data"
IEM_MRMS_BASE = "https://mtarchive.geol.iastate.edu"
AWS_MRMS_BASE = "https://noaa-mrms-pds.s3.amazonaws.com"
AWS_MRMS_PRODUCT = "CONUS/MultiSensor_QPE_01H_Pass2_00.00"

# Default parent folder in Google Drive: ppr-data/07_open-ppr-tile-caches
DEFAULT_GDRIVE_PARENT_ID = "1Fgwp5C2bjxOx5pfRFJTDlHPzxqgMT6TD"
DEFAULT_GDRIVE_SUBFOLDER = "radar_precip"

ECCODES_CANDIDATES = [
    "/opt/homebrew/lib/libeccodes.dylib",
    "/usr/local/lib/libeccodes.dylib",
    "libeccodes.dylib",
    "libeccodes.so",
]


# ---------------------------------------------------------------------------
# Per-process ecCodes C wrapper (lossless native GRIB1 & GRIB2 cropping)
# ---------------------------------------------------------------------------

class EcCodesCropper:
    """In-process lossless native GRIB1/GRIB2 spatial subsetter via libeccodes."""

    def __init__(self, lon_min: float, lon_max: float, lat_min: float, lat_max: float):
        self.lon_min = lon_min
        self.lon_max = lon_max
        self.lat_min = lat_min
        self.lat_max = lat_max
        self.lib = self._load_lib()
        self._bind_signatures()
        # Cache exact index crop plans keyed by grid signature so static grids
        # (HRAP 1121x881, MRMS 7000x3500) only solve CRS/corner math once.
        self._plan_cache: Dict[Tuple, Dict] = {}

    @staticmethod
    def _load_lib() -> ctypes.CDLL:
        last_err = None
        for path in ECCODES_CANDIDATES:
            if os.path.sep in path and not os.path.exists(path):
                continue
            try:
                return ctypes.CDLL(path)
            except OSError as exc:
                last_err = exc
        raise RuntimeError(
            f"Could not load libeccodes from {ECCODES_CANDIDATES}: {last_err}"
        )

    def _bind_signatures(self) -> None:
        lib = self.lib
        c_void_p = ctypes.c_void_p
        c_char_p = ctypes.c_char_p
        c_int = ctypes.c_int
        c_long = ctypes.c_long
        c_double = ctypes.c_double
        c_size_t = ctypes.c_size_t

        lib.codes_handle_new_from_message_copy.argtypes = [c_void_p, c_void_p, c_size_t]
        lib.codes_handle_new_from_message_copy.restype = c_void_p
        lib.codes_handle_delete.argtypes = [c_void_p]
        lib.codes_handle_delete.restype = c_int
        lib.codes_get_long.argtypes = [c_void_p, c_char_p, ctypes.POINTER(c_long)]
        lib.codes_get_long.restype = c_int
        lib.codes_set_long.argtypes = [c_void_p, c_char_p, c_long]
        lib.codes_set_long.restype = c_int
        lib.codes_get_double.argtypes = [c_void_p, c_char_p, ctypes.POINTER(c_double)]
        lib.codes_get_double.restype = c_int
        lib.codes_set_double.argtypes = [c_void_p, c_char_p, c_double]
        lib.codes_set_double.restype = c_int
        lib.codes_get_size.argtypes = [c_void_p, c_char_p, ctypes.POINTER(c_size_t)]
        lib.codes_get_size.restype = c_int
        lib.codes_get_double_array.argtypes = [
            c_void_p, c_char_p, ctypes.POINTER(c_double), ctypes.POINTER(c_size_t)
        ]
        lib.codes_get_double_array.restype = c_int
        lib.codes_set_double_array.argtypes = [
            c_void_p, c_char_p, ctypes.POINTER(c_double), c_size_t
        ]
        lib.codes_set_double_array.restype = c_int
        lib.codes_get_string.argtypes = [
            c_void_p, c_char_p, c_char_p, ctypes.POINTER(c_size_t)
        ]
        lib.codes_get_string.restype = c_int
        lib.codes_set_string.argtypes = [
            c_void_p, c_char_p, c_char_p, ctypes.POINTER(c_size_t)
        ]
        lib.codes_set_string.restype = c_int
        lib.codes_get_message.argtypes = [
            c_void_p, ctypes.POINTER(c_void_p), ctypes.POINTER(c_size_t)
        ]
        lib.codes_get_message.restype = c_int

    def _g_long(self, h, k: str) -> int:
        v = ctypes.c_long()
        rc = self.lib.codes_get_long(h, k.encode(), ctypes.byref(v))
        if rc != 0:
            raise RuntimeError(f"ecCodes get_long({k}) failed with rc={rc}")
        return v.value

    def _s_long(self, h, k: str, val: int) -> None:
        rc = self.lib.codes_set_long(h, k.encode(), int(val))
        if rc != 0:
            raise RuntimeError(f"ecCodes set_long({k}={val}) failed with rc={rc}")

    def _g_dbl(self, h, k: str) -> float:
        v = ctypes.c_double()
        rc = self.lib.codes_get_double(h, k.encode(), ctypes.byref(v))
        if rc != 0:
            raise RuntimeError(f"ecCodes get_double({k}) failed with rc={rc}")
        return v.value

    def _s_dbl(self, h, k: str, val: float) -> None:
        rc = self.lib.codes_set_double(h, k.encode(), float(val))
        if rc != 0:
            raise RuntimeError(f"ecCodes set_double({k}={val}) failed with rc={rc}")

    def _g_str(self, h, k: str) -> str:
        buf = ctypes.create_string_buffer(256)
        sz = ctypes.c_size_t(256)
        rc = self.lib.codes_get_string(h, k.encode(), buf, ctypes.byref(sz))
        if rc != 0:
            raise RuntimeError(f"ecCodes get_string({k}) failed with rc={rc}")
        return buf.value.decode("ascii", errors="replace")

    def _s_str(self, h, k: str, val: str) -> None:
        b = val.encode("ascii")
        sz = ctypes.c_size_t(len(b))
        rc = self.lib.codes_set_string(h, k.encode(), b, ctypes.byref(sz))
        if rc != 0:
            raise RuntimeError(f"ecCodes set_string({k}={val}) failed with rc={rc}")

    def _g_arr(self, h, k: str) -> np.ndarray:
        sz = ctypes.c_size_t()
        rc = self.lib.codes_get_size(h, k.encode(), ctypes.byref(sz))
        if rc != 0:
            raise RuntimeError(f"ecCodes get_size({k}) failed with rc={rc}")
        arr = np.empty(sz.value, dtype=np.float64)
        rc = self.lib.codes_get_double_array(
            h, k.encode(), arr.ctypes.data_as(ctypes.POINTER(ctypes.c_double)), ctypes.byref(sz)
        )
        if rc != 0:
            raise RuntimeError(f"ecCodes get_double_array({k}) failed with rc={rc}")
        return arr

    def _s_arr(self, h, k: str, arr: np.ndarray) -> None:
        arr = np.ascontiguousarray(arr, dtype=np.float64)
        rc = self.lib.codes_set_double_array(
            h, k.encode(), arr.ctypes.data_as(ctypes.POINTER(ctypes.c_double)), arr.size
        )
        if rc != 0:
            raise RuntimeError(f"ecCodes set_double_array({k}) failed with rc={rc}")

    def _get_message_bytes(self, h) -> bytes:
        ptr = ctypes.c_void_p()
        sz = ctypes.c_size_t()
        rc = self.lib.codes_get_message(h, ctypes.byref(ptr), ctypes.byref(sz))
        if rc != 0:
            raise RuntimeError(f"ecCodes get_message failed with rc={rc}")
        return ctypes.string_at(ptr.value, sz.value)

    def _build_regular_ll_plan(self, h, ni: int, nj: int) -> Dict:
        la1 = self._g_dbl(h, "latitudeOfFirstGridPointInDegrees")
        lo1 = self._g_dbl(h, "longitudeOfFirstGridPointInDegrees")
        la2 = self._g_dbl(h, "latitudeOfLastGridPointInDegrees")
        lo2 = self._g_dbl(h, "longitudeOfLastGridPointInDegrees")
        use_360 = lo1 > 180.0 or lo2 > 180.0
        lon_lo = self.lon_min + 360.0 if use_360 else self.lon_min
        lon_hi = self.lon_max + 360.0 if use_360 else self.lon_max
        lats = np.linspace(la1, la2, nj)
        lons = np.linspace(lo1, lo2, ni)
        j_idx = np.where((lats >= self.lat_min) & (lats <= self.lat_max))[0]
        i_idx = np.where((lons >= lon_lo) & (lons <= lon_hi))[0]
        if len(j_idx) == 0 or len(i_idx) == 0:
            raise RuntimeError("Empty intersection with regular_ll grid")
        j0, j1 = int(j_idx[0]), int(j_idx[-1])
        i0, i1 = int(i_idx[0]), int(i_idx[-1])
        return {
            "gridType": "regular_ll",
            "j0": j0,
            "j1": j1,
            "i0": i0,
            "i1": i1,
            "ni_new": i1 - i0 + 1,
            "nj_new": j1 - j0 + 1,
            "la1_new": float(lats[j0]),
            "lo1_new": float(lons[i0]),
            "la2_new": float(lats[j1]),
            "lo2_new": float(lons[i1]),
        }

    def _build_polar_stereo_plan(self, h, raw_bytes: bytes, ed: int, ni: int, nj: int) -> Dict:
        lo1_orig = self._g_dbl(h, "longitudeOfFirstGridPointInDegrees")
        j_pos = self._g_long(h, "jScansPositively")

        # Project dense perimeter of buffered WGS84 bbox using GDAL/rasterio's exact CRS
        # for this GRIB file so the cropped origin aligns to <1 m in GDAL/terra/rasterio!
        with MemoryFile(raw_bytes) as mem:
            with mem.open() as ds:
                crs = ds.crs
                tf = ds.transform
                inv_tf = ~tf

                xs_deg = np.linspace(self.lon_min, self.lon_max, 64)
                ys_deg = np.linspace(self.lat_min, self.lat_max, 64)
                perim_lon = np.concatenate([
                    xs_deg, xs_deg,
                    np.full_like(ys_deg, self.lon_min),
                    np.full_like(ys_deg, self.lon_max),
                ])
                perim_lat = np.concatenate([
                    np.full_like(xs_deg, self.lat_min),
                    np.full_like(xs_deg, self.lat_max),
                    ys_deg, ys_deg,
                ])
                px, py = transform("EPSG:4326", crs, perim_lon.tolist(), perim_lat.tolist())
                cols, rows = [], []
                for x, y in zip(px, py):
                    c, r = inv_tf * (x, y)
                    cols.append(c)
                    rows.append(r)
                cols = np.asarray(cols)
                rows = np.asarray(rows)

                # Convert rasterio rows (top=0) to GRIB j index
                if j_pos == 1:
                    grib_js = (nj - 1) - rows
                else:
                    grib_js = rows

                i0_req = max(0, int(np.floor(cols.min())) - 3)
                i1_req = min(ni - 1, int(np.ceil(cols.max())) + 3)
                j0_req = max(0, int(np.floor(grib_js.min())) - 3)
                j1_req = min(nj - 1, int(np.ceil(grib_js.max())) + 3)

                if ed == 1:
                    # GRIB1 stores La1/Lo1 to 0.001 deg (millidegrees).
                    # Search slightly outward (never shrinking coverage!) for the
                    # corner pixel whose exact CRS (lat, lon) lands closest to an
                    # integer millidegree, giving sub-meter grid alignment!
                    best = None
                    j_lo = max(0, j0_req - 15)
                    i_lo = max(0, i0_req - 15)
                    for jg in range(j_lo, j0_req + 1):
                        rr = (nj - 1 - jg) if j_pos == 1 else jg
                        for ig in range(i_lo, i0_req + 1):
                            x, y = tf * (ig + 0.5, rr + 0.5)
                            lo, la = transform(crs, "EPSG:4326", [x], [y])
                            lo, la = lo[0], la[0]
                            err = abs(la - round(la, 3)) + abs(lo - round(lo, 3))
                            if best is None or err < best[0]:
                                best = (err, jg, ig, la, lo)
                    _, j0, i0, la1_new, lo1_new = best
                else:
                    j0, i0 = j0_req, i0_req
                    rr = (nj - 1 - j0) if j_pos == 1 else j0
                    x, y = tf * (i0 + 0.5, rr + 0.5)
                    lo, la = transform(crs, "EPSG:4326", [x], [y])
                    la1_new, lo1_new = float(la[0]), float(lo[0])

                if lo1_orig < 0 and lo1_new > 180.0:
                    lo1_new -= 360.0
                elif lo1_orig >= 0 and lo1_new < 0:
                    lo1_new += 360.0

                return {
                    "gridType": "polar_stereographic",
                    "j0": j0,
                    "j1": j1_req,
                    "i0": i0,
                    "i1": i1_req,
                    "ni_new": i1_req - i0 + 1,
                    "nj_new": j1_req - j0 + 1,
                    "la1_new": float(la1_new),
                    "lo1_new": float(lo1_new),
                }

    def crop(self, raw_bytes: bytes) -> bytes:
        h = self.lib.codes_handle_new_from_message_copy(None, raw_bytes, len(raw_bytes))
        if not h:
            raise RuntimeError("Failed to decode GRIB message")
        try:
            ed = self._g_long(h, "edition")
            gt = self._g_str(h, "gridType")
            ni = self._g_long(h, "Ni")
            nj = self._g_long(h, "Nj")
            la1 = round(self._g_dbl(h, "latitudeOfFirstGridPointInDegrees"), 6)
            lo1 = round(self._g_dbl(h, "longitudeOfFirstGridPointInDegrees"), 6)
            sig = (ed, gt, ni, nj, la1, lo1)

            plan = self._plan_cache.get(sig)
            if plan is None:
                if gt == "regular_ll":
                    plan = self._build_regular_ll_plan(h, ni, nj)
                elif gt == "polar_stereographic":
                    plan = self._build_polar_stereo_plan(h, raw_bytes, ed, ni, nj)
                else:
                    raise ValueError(f"Unsupported GRIB gridType: {gt}")
                self._plan_cache[sig] = plan

            vals = self._g_arr(h, "values").reshape((nj, ni))
            sub = vals[plan["j0"] : plan["j1"] + 1, plan["i0"] : plan["i1"] + 1]

            self._s_long(h, "Ni", plan["ni_new"])
            self._s_long(h, "Nj", plan["nj_new"])
            self._s_dbl(h, "latitudeOfFirstGridPointInDegrees", plan["la1_new"])
            self._s_dbl(h, "longitudeOfFirstGridPointInDegrees", plan["lo1_new"])
            if gt == "regular_ll":
                self._s_dbl(h, "latitudeOfLastGridPointInDegrees", plan["la2_new"])
                self._s_dbl(h, "longitudeOfLastGridPointInDegrees", plan["lo2_new"])
            flat = sub.ravel()
            if flat.size > 0 and float(flat.min()) == float(flat.max()):
                # ecCodes grid_png can emit an invalid empty-Section-7 message
                # (bitsPerValue != 0 with section7Length == 5) or fail on constant
                # cropped fields. Always pack constant fields as grid_simple
                # (bitsPerValue = 0, ~179 bytes, cleanly readable by ecCodes).
                self._s_str(h, "packingType", "grid_simple")
                self._s_arr(h, "values", flat)
            else:
                try:
                    self._s_arr(h, "values", flat)
                except RuntimeError:
                    self._s_str(h, "packingType", "grid_simple")
                    self._s_arr(h, "values", flat)
            return self._get_message_bytes(h)
        finally:
            self.lib.codes_handle_delete(h)


# ---------------------------------------------------------------------------
# Worker process globals & helpers
# ---------------------------------------------------------------------------

_WORKER_CROPPER: Optional[EcCodesCropper] = None
_WORKER_SESSION: Optional[requests.Session] = None
_WORKER_RATE_LOCK = None
_WORKER_NEXT_TS = None
_WORKER_MIN_INTERVAL = 0.0


def _init_worker(lon_min: float, lon_max: float, lat_min: float, lat_max: float,
                 rate_lock, next_ts, min_interval: float) -> None:
    global _WORKER_CROPPER, _WORKER_SESSION, _WORKER_RATE_LOCK, _WORKER_NEXT_TS, _WORKER_MIN_INTERVAL
    _WORKER_CROPPER = EcCodesCropper(lon_min, lon_max, lat_min, lat_max)
    _WORKER_SESSION = requests.Session()
    _WORKER_SESSION.headers.update({"User-Agent": USER_AGENT})
    adapter = requests.adapters.HTTPAdapter(pool_connections=4, pool_maxsize=4)
    _WORKER_SESSION.mount("https://", adapter)
    _WORKER_SESSION.mount("http://", adapter)
    _WORKER_RATE_LOCK = rate_lock
    _WORKER_NEXT_TS = next_ts
    _WORKER_MIN_INTERVAL = min_interval


def _throttle() -> None:
    if _WORKER_MIN_INTERVAL <= 0.0 or _WORKER_RATE_LOCK is None:
        return
    with _WORKER_RATE_LOCK:
        now = time.monotonic()
        wait = _WORKER_NEXT_TS.value - now
        if wait > 0:
            time.sleep(wait)
            now = time.monotonic()
        _WORKER_NEXT_TS.value = now + _WORKER_MIN_INTERVAL


def _bump_backoff(extra_sec: float) -> None:
    if _WORKER_RATE_LOCK is None:
        time.sleep(extra_sec)
        return
    with _WORKER_RATE_LOCK:
        target = time.monotonic() + extra_sec
        if target > _WORKER_NEXT_TS.value:
            _WORKER_NEXT_TS.value = target


def _http_get_bytes(url: str, max_retries: int = 6, timeout: int = 45) -> Tuple[int, Optional[bytes], str]:
    """Fetch URL with polite throttling and exponential backoff on 429/5xx."""
    assert _WORKER_SESSION is not None
    last_err = ""
    for attempt in range(max_retries):
        _throttle()
        try:
            resp = _WORKER_SESSION.get(url, timeout=timeout)
            if resp.status_code == 200:
                return 200, resp.content, ""
            if resp.status_code == 404:
                return 404, None, "404"
            if resp.status_code in (429, 500, 502, 503, 504):
                retry_after = resp.headers.get("Retry-After")
                delay = float(retry_after) if (retry_after and retry_after.isdigit()) else min(30.0, 1.5 * (2 ** attempt))
                _bump_backoff(delay)
                time.sleep(delay)
                last_err = f"HTTP {resp.status_code}"
                continue
            return resp.status_code, None, f"HTTP {resp.status_code}"
        except Exception as exc:
            delay = min(20.0, 1.0 * (2 ** attempt))
            time.sleep(delay)
            last_err = str(exc)
    return -1, None, last_err


def _atomic_write(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_name(f".{path.name}.{os.getpid()}.tmp")
    with open(tmp, "wb") as fh:
        fh.write(data)
    os.replace(tmp, path)


def _fetch_and_crop_one(task: Tuple[str, str, bool]) -> Tuple[str, str, int, str]:
    """Download one GRIB(.gz) URL, crop in memory, write atomically.

    Returns (status, out_path_str, out_bytes, detail)
      status in {'ok', 'skip', 'missing', 'err'}
    """
    url, out_path_str, is_gzipped = task
    out_path = Path(out_path_str)
    if out_path.exists() and out_path.stat().st_size > 128:
        return ("skip", out_path_str, out_path.stat().st_size, "")

    code, raw, err = _http_get_bytes(url)
    if code == 404:
        return ("missing", out_path_str, 0, url)
    if code != 200 or raw is None:
        return ("err", out_path_str, 0, f"{err} | {url}")

    try:
        if is_gzipped:
            raw = gzip.decompress(raw)
        assert _WORKER_CROPPER is not None
        cropped = _WORKER_CROPPER.crop(raw)
        _atomic_write(out_path, cropped)
        return ("ok", out_path_str, len(cropped), "")
    except Exception as exc:
        return ("err", out_path_str, 0, f"crop error: {exc} | {url}")


# ---------------------------------------------------------------------------
# Day-level task builders (Stage IV, MRMS S3, MRMS IEM)
# ---------------------------------------------------------------------------

def _iter_dates(start: dt.date, end: dt.date):
    cur = start
    while cur <= end:
        yield cur
        cur += dt.timedelta(days=1)


def _process_stage4_year(year: int, start_date: dt.date, end_date: dt.date,
                         out_root: Path, workers: int, iem_rps: float) -> Dict:
    y_start = max(start_date, dt.date(year, 1, 1))
    y_end = min(end_date, dt.date(year, 12, 31))
    tasks = []
    for d in _iter_dates(y_start, y_end):
        ymd = d.strftime("%Y%m%d")
        url = f"{IEM_ST4_BASE}/{d:%Y/%m/%d}/stage4/ST4.{ymd}12.24h.grib"
        out_p = out_root / "stage4_24h" / f"{year:04d}" / f"ST4.{ymd}12.24h.grib"
        tasks.append((url, str(out_p), False))
    return _run_task_batch("stage4_24h", year, tasks, out_root, workers, min_interval=(1.0 / iem_rps if iem_rps > 0 else 0.0))


def _list_s3_day_keys(day: dt.date, session: requests.Session) -> List[str]:
    prefix = f"{AWS_MRMS_PRODUCT}/{day:%Y%m%d}/"
    url = f"{AWS_MRMS_BASE}/?list-type=2&prefix={urllib.parse.quote(prefix)}&max-keys=1000"
    for attempt in range(5):
        try:
            r = session.get(url, timeout=30)
            if r.status_code == 200:
                root = ET.fromstring(r.content)
                ns = {"s3": "http://s3.amazonaws.com/doc/2006-03-01/"}
                keys = [e.text for e in root.findall(".//s3:Contents/s3:Key", ns) if e.text and e.text.endswith(".grib2.gz")]
                return keys
            time.sleep(1.5 * (2 ** attempt))
        except Exception:
            time.sleep(1.5 * (2 ** attempt))
    return []


def _process_mrms_s3_day(day_iso: str, out_root_str: str) -> Dict:
    """Worker-side S3 day fetch + crop (lists day keys once, crops all 24 hours)."""
    day = dt.date.fromisoformat(day_iso)
    out_dir = Path(out_root_str) / "mrms_multisensor_01h" / f"{day:%Y}" / f"{day:%m}"
    # Fast skip check: if >= 24 files for this date already exist, skip S3 listing!
    ymd = day.strftime("%Y%m%d")
    if out_dir.exists():
        existing = list(out_dir.glob(f"*_{ymd}-*.grib2"))
        if len(existing) >= 24 and all(p.stat().st_size > 128 for p in existing):
            return {"day": day_iso, "ok": 0, "skip": len(existing), "missing": 0, "err": 0,
                    "bytes": sum(p.stat().st_size for p in existing), "errors": []}

    assert _WORKER_SESSION is not None
    keys = _list_s3_day_keys(day, _WORKER_SESSION)
    if not keys:
        return {"day": day_iso, "ok": 0, "skip": 0, "missing": 1, "err": 0, "bytes": 0,
                "errors": [f"empty S3 prefix {day_iso}"]}

    # Keep one file per hour (preferring exact HH0000 if multiple exist)
    by_hour: Dict[str, str] = {}
    for k in sorted(keys):
        fname = k.rsplit("/", 1)[-1]
        m = re.search(r"_(\d{8})-(\d{2})\d{4}\.grib2\.gz$", fname)
        if not m:
            continue
        hr = m.group(2)
        if hr not in by_hour or fname.endswith(f"-{hr}0000.grib2.gz"):
            by_hour[hr] = k

    stats = {"day": day_iso, "ok": 0, "skip": 0, "missing": 0, "err": 0, "bytes": 0, "errors": []}
    for hr in sorted(by_hour.keys()):
        key = by_hour[hr]
        fname = key.rsplit("/", 1)[-1][:-3]  # strip .gz -> .grib2
        out_p = out_dir / fname
        url = f"{AWS_MRMS_BASE}/{key}"
        st, _, nbytes, detail = _fetch_and_crop_one((url, str(out_p), True))
        stats[st] += 1
        stats["bytes"] += nbytes
        if st in ("err", "missing"):
            stats["errors"].append(detail)
    return stats


def _process_mrms_s3_year(year: int, start_date: dt.date, end_date: dt.date,
                          out_root: Path, workers: int) -> Dict:
    y_start = max(start_date, dt.date(year, 1, 1))
    y_end = min(end_date, dt.date(year, 12, 31))
    days = [d.isoformat() for d in _iter_dates(y_start, y_end)]
    t0 = time.monotonic()
    totals = {"ok": 0, "skip": 0, "missing": 0, "err": 0, "bytes": 0}
    err_lines: List[str] = []

    with ProcessPoolExecutor(
        max_workers=workers,
        initializer=_init_worker,
        initargs=(LON_MIN, LON_MAX, LAT_MIN, LAT_MAX, None, None, 0.0),
    ) as ex:
        futs = [ex.submit(_process_mrms_s3_day, d, str(out_root)) for d in days]
        done_days = 0
        for fut in as_completed(futs):
            res = fut.result()
            done_days += 1
            for k in ("ok", "skip", "missing", "err", "bytes"):
                totals[k] += res[k]
            err_lines.extend(res["errors"])
            if done_days % 25 == 0 or done_days == len(days):
                el = time.monotonic() - t0
                print(
                    f"[mrms_multisensor_01h {year}] {done_days}/{len(days)} days | "
                    f"ok={totals['ok']} skip={totals['skip']} miss={totals['missing']} err={totals['err']} | "
                    f"{totals['bytes']/1e6:.1f} MB | {el:.1f}s",
                    flush=True,
                )

    _write_manifest(out_root / "mrms_multisensor_01h", year, totals, err_lines)
    return totals


def _process_mrms_iem_day(day_iso: str, out_root_str: str) -> Dict:
    """Worker-side IEM MTArchive GaugeCorr_QPE_01H day fetch + crop."""
    day = dt.date.fromisoformat(day_iso)
    ymd = day.strftime("%Y%m%d")
    out_dir = Path(out_root_str) / "mrms_gaugecorr_01h" / f"{day:%Y}" / f"{day:%m}"
    if out_dir.exists():
        existing = list(out_dir.glob(f"*_{ymd}-*.grib2"))
        if len(existing) >= 24 and all(p.stat().st_size > 128 for p in existing):
            return {"day": day_iso, "ok": 0, "skip": len(existing), "missing": 0, "err": 0,
                    "bytes": sum(p.stat().st_size for p in existing), "errors": []}

    dir_url = f"{IEM_MRMS_BASE}/{day:%Y/%m/%d}/mrms/ncep/GaugeCorr_QPE_01H/"
    code, raw_html, err = _http_get_bytes(dir_url)
    if code == 404:
        return {"day": day_iso, "ok": 0, "skip": 0, "missing": 1, "err": 0, "bytes": 0,
                "errors": [f"404 dir {dir_url}"]}
    if code != 200 or raw_html is None:
        return {"day": day_iso, "ok": 0, "skip": 0, "missing": 0, "err": 1, "bytes": 0,
                "errors": [f"{err} dir {dir_url}"]}

    html = raw_html.decode("utf-8", errors="ignore")
    fnames = sorted(set(re.findall(r'href="([^"]+\.grib2\.gz)"', html)))
    if not fnames:
        return {"day": day_iso, "ok": 0, "skip": 0, "missing": 1, "err": 0, "bytes": 0,
                "errors": [f"no grib2.gz in {dir_url}"]}

    by_hour: Dict[str, str] = {}
    for fn in fnames:
        m = re.search(r"_(\d{8})-(\d{2})\d{4}\.grib2\.gz$", fn)
        if not m:
            continue
        hr = m.group(2)
        if hr not in by_hour or fn.endswith(f"-{hr}0000.grib2.gz"):
            by_hour[hr] = fn

    stats = {"day": day_iso, "ok": 0, "skip": 0, "missing": 0, "err": 0, "bytes": 0, "errors": []}
    for hr in sorted(by_hour.keys()):
        fn = by_hour[hr]
        out_p = out_dir / fn[:-3]  # strip .gz -> .grib2
        url = dir_url + fn
        st, _, nbytes, detail = _fetch_and_crop_one((url, str(out_p), True))
        stats[st] += 1
        stats["bytes"] += nbytes
        if st in ("err", "missing"):
            stats["errors"].append(detail)
    return stats


def _process_mrms_iem_year(year: int, start_date: dt.date, end_date: dt.date,
                           out_root: Path, workers: int, iem_rps: float) -> Dict:
    y_start = max(start_date, dt.date(year, 1, 1))
    y_end = min(end_date, dt.date(year, 12, 31))
    days = [d.isoformat() for d in _iter_dates(y_start, y_end)]
    t0 = time.monotonic()
    totals = {"ok": 0, "skip": 0, "missing": 0, "err": 0, "bytes": 0}
    err_lines: List[str] = []

    mgr = mp.Manager()
    rate_lock = mgr.Lock()
    next_ts = mgr.Value("d", 0.0)
    min_interval = (1.0 / iem_rps) if iem_rps > 0 else 0.0

    with ProcessPoolExecutor(
        max_workers=workers,
        initializer=_init_worker,
        initargs=(LON_MIN, LON_MAX, LAT_MIN, LAT_MAX, rate_lock, next_ts, min_interval),
    ) as ex:
        futs = [ex.submit(_process_mrms_iem_day, d, str(out_root)) for d in days]
        done_days = 0
        for fut in as_completed(futs):
            res = fut.result()
            done_days += 1
            for k in ("ok", "skip", "missing", "err", "bytes"):
                totals[k] += res[k]
            err_lines.extend(res["errors"])
            if done_days % 15 == 0 or done_days == len(days):
                el = time.monotonic() - t0
                print(
                    f"[mrms_gaugecorr_01h {year}] {done_days}/{len(days)} days | "
                    f"ok={totals['ok']} skip={totals['skip']} miss={totals['missing']} err={totals['err']} | "
                    f"{totals['bytes']/1e6:.1f} MB | {el:.1f}s",
                    flush=True,
                )

    _write_manifest(out_root / "mrms_gaugecorr_01h", year, totals, err_lines)
    return totals


def _run_task_batch(dataset: str, year: int, tasks: List[Tuple[str, str, bool]],
                    out_root: Path, workers: int, min_interval: float) -> Dict:
    t0 = time.monotonic()
    totals = {"ok": 0, "skip": 0, "missing": 0, "err": 0, "bytes": 0}
    err_lines: List[str] = []

    mgr = mp.Manager()
    rate_lock = mgr.Lock()
    next_ts = mgr.Value("d", 0.0)

    with ProcessPoolExecutor(
        max_workers=workers,
        initializer=_init_worker,
        initargs=(LON_MIN, LON_MAX, LAT_MIN, LAT_MAX, rate_lock, next_ts, min_interval),
    ) as ex:
        futs = [ex.submit(_fetch_and_crop_one, t) for t in tasks]
        done = 0
        for fut in as_completed(futs):
            st, _, nbytes, detail = fut.result()
            done += 1
            totals[st] += 1
            totals["bytes"] += nbytes
            if st in ("err", "missing"):
                err_lines.append(f"{st}: {detail}")
            if done % 50 == 0 or done == len(tasks):
                el = time.monotonic() - t0
                print(
                    f"[{dataset} {year}] {done}/{len(tasks)} | "
                    f"ok={totals['ok']} skip={totals['skip']} miss={totals['missing']} err={totals['err']} | "
                    f"{totals['bytes']/1e6:.1f} MB | {el:.1f}s",
                    flush=True,
                )

    _write_manifest(out_root / dataset, year, totals, err_lines)
    return totals


def _write_manifest(ds_dir: Path, year: int, totals: Dict, err_lines: List[str]) -> None:
    ds_dir.mkdir(parents=True, exist_ok=True)
    rec = {
        "year": year,
        "timestamp_utc": dt.datetime.now(dt.timezone.utc).isoformat(),
        "bbox": [LON_MIN, LAT_MIN, LON_MAX, LAT_MAX],
        **totals,
        "n_notes": len(err_lines),
        "notes_sample": err_lines[:50],
    }
    (ds_dir / f"_manifest_{year:04d}.json").write_text(json.dumps(rec, indent=2) + "\n")


# ---------------------------------------------------------------------------
# Google Drive incremental yearly .tar.zst backup
# ---------------------------------------------------------------------------

def _run_gdrive(args: List[str], max_retries: int = 6) -> subprocess.CompletedProcess:
    last_err = None
    for attempt in range(max_retries):
        res = subprocess.run(["gdrive", *args], capture_output=True, text=True)
        if res.returncode == 0:
            return res
        last_err = f"rc={res.returncode} stderr={res.stderr.strip()!r}"
        delay = min(45.0, 2.0 * (2 ** attempt))
        print(f"[drive] retry {attempt+1}/{max_retries} in {delay:.0f}s after error: {last_err}", flush=True)
        time.sleep(delay)
    raise RuntimeError(f"gdrive {' '.join(args)} failed after {max_retries} retries: {last_err}")


def _gdrive_ensure_subfolder(parent_id: str, name: str) -> str:
    res = _run_gdrive(["readonly", "ls", parent_id, "--max", "0", "--json"])
    items = json.loads(res.stdout) if res.stdout.strip() else []
    if isinstance(items, dict):
        items = items.get("files", items.get("items", []))
    for it in items:
        if it.get("name") == name and "folder" in str(it.get("mimeType", "")):
            return it["id"]
    mk = _run_gdrive(["mutate", "mkdir", name, "--parent", parent_id, "--json"])
    txt = mk.stdout.strip()
    if txt.startswith("{"):
        return json.loads(txt)["id"]
    m = re.search(r"ID:\s*([A-Za-z0-9_-]+)", txt)
    if m:
        return m.group(1)
    raise RuntimeError(f"Could not parse Drive folder ID from: {txt}")


def _gdrive_existing_files(folder_id: str) -> Dict[str, Tuple[str, int]]:
    res = _run_gdrive(["readonly", "ls", folder_id, "--max", "0", "--json"])
    items = json.loads(res.stdout) if res.stdout.strip() else []
    if isinstance(items, dict):
        items = items.get("files", items.get("items", []))
    out: Dict[str, Tuple[str, int]] = {}
    for it in items:
        nm = it.get("name")
        fid = it.get("id")
        sz = it.get("size")
        if nm and fid:
            out[nm] = (str(fid), int(sz) if sz is not None else -1)
    return out


def backup_year_to_drive(ds_name: str, year: int, out_root: Path,
                         drive_folder_id: str, force: bool = False) -> None:
    year_dir = out_root / ds_name / f"{year:04d}"
    if not year_dir.exists():
        print(f"[drive] skip {ds_name}/{year}: directory missing", flush=True)
        return
    n_files = sum(1 for p in year_dir.rglob("*") if p.is_file() and not p.name.startswith("."))
    if n_files == 0:
        print(f"[drive] skip {ds_name}/{year}: 0 files", flush=True)
        return

    archive_name = f"open-ppr-tile_{ds_name}_{year:04d}.tar.zst"
    existing = _gdrive_existing_files(drive_folder_id)
    prev = existing.get(archive_name)
    if not force and prev is not None and prev[1] > 0:
        print(f"[drive] already backed up {archive_name} ({prev[1]/1e6:.1f} MB)", flush=True)
        return

    with tempfile.TemporaryDirectory(prefix="radar_zst_") as tmpdir:
        tar_path = Path(tmpdir) / archive_name
        t0 = time.monotonic()
        # Stream tar -> zstd -T0 -3 (fast multi-threaded compression)
        cmd = f"tar -C {shlex.quote(str(out_root / ds_name))} -cf - {year:04d} | zstd -T0 -3 -q -o {shlex.quote(str(tar_path))}"
        subprocess.run(["bash", "-lc", cmd], check=True)
        sz = tar_path.stat().st_size
        print(
            f"[drive] archived {archive_name} ({n_files} files -> {sz/1e6:.1f} MB in {time.monotonic()-t0:.1f}s); uploading...",
            flush=True,
        )
        t1 = time.monotonic()
        if prev is not None:
            _run_gdrive(["mutate", "update", prev[0], str(tar_path)])
        else:
            _run_gdrive(["mutate", "upload", str(tar_path), "--parent", drive_folder_id])
        # Verify upload size on Drive
        post = _gdrive_existing_files(drive_folder_id)
        remote_sz = post[archive_name][1] if archive_name in post else None
        if remote_sz != sz:
            raise RuntimeError(
                f"Drive verification mismatch for {archive_name}: local={sz}, remote={remote_sz}"
            )
        print(
            f"[drive] verified {archive_name} ({sz/1e6:.1f} MB) in {time.monotonic()-t1:.1f}s",
            flush=True,
        )


# ---------------------------------------------------------------------------
# CLI Entrypoint
# ---------------------------------------------------------------------------

def parse_args() -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Streaming NOAA Stage IV + MRMS cropped GRIB fetcher")
    p.add_argument(
        "--datasets",
        nargs="+",
        choices=["stage4", "mrms_s3", "mrms_iem"],
        default=["stage4", "mrms_s3", "mrms_iem"],
        help="Datasets to fetch (default: all three)",
    )
    p.add_argument("--out-dir", type=Path, default=DEFAULT_OUT_DIR)
    p.add_argument("--start-year", type=int, default=None, help="Optional override start year")
    p.add_argument("--start-date", type=str, default=None, help="Optional override start date YYYY-MM-DD")
    p.add_argument("--end-date", type=str, default=DEFAULT_END_DATE.isoformat(), help="Inclusive end date YYYY-MM-DD")
    p.add_argument("--workers", type=int, default=6, help="Worker processes for S3 (IEM capped at --iem-workers)")
    p.add_argument("--iem-workers", type=int, default=2, help="Worker processes for IEM endpoints (respects 429 limits)")
    p.add_argument("--iem-rps", type=float, default=2.5, help="Max requests/sec across IEM workers")
    p.add_argument("--backup-drive", action="store_true", help="Archive each finished year (.tar.zst) to Google Drive")
    p.add_argument("--backup-only", action="store_true", help="Skip downloading; only archive/upload completed years")
    p.add_argument("--force-backup", action="store_true", help="Re-upload yearly archives even if present on Drive")
    p.add_argument("--drive-parent-id", type=str, default=DEFAULT_GDRIVE_PARENT_ID)
    p.add_argument("--drive-subfolder", type=str, default=DEFAULT_GDRIVE_SUBFOLDER)
    return p.parse_args()


def main() -> int:
    args = parse_args()
    end_date = dt.date.fromisoformat(args.end_date)
    args.out_dir.mkdir(parents=True, exist_ok=True)

    drive_folder_id = None
    if args.backup_drive or args.backup_only:
        drive_folder_id = _gdrive_ensure_subfolder(args.drive_parent_id, args.drive_subfolder)
        print(f"[drive] Target Drive folder '{args.drive_subfolder}' ID = {drive_folder_id}", flush=True)

    start_override = dt.date.fromisoformat(args.start_date) if args.start_date else (
        dt.date(args.start_year, 1, 1) if args.start_year else None
    )

    for ds in args.datasets:
        if ds == "stage4":
            d_start = max(STAGE4_START, start_override) if start_override else STAGE4_START
            d_end = end_date
            ds_dir_name = "stage4_24h"
            years = list(range(d_start.year, d_end.year + 1))
            for yr in years:
                if not args.backup_only:
                    _process_stage4_year(yr, d_start, d_end, args.out_dir, args.iem_workers, args.iem_rps)
                if drive_folder_id:
                    backup_year_to_drive(ds_dir_name, yr, args.out_dir, drive_folder_id, force=args.force_backup)

        elif ds == "mrms_s3":
            d_start = max(MRMS_S3_START, start_override) if start_override else MRMS_S3_START
            d_end = end_date
            ds_dir_name = "mrms_multisensor_01h"
            years = list(range(d_start.year, d_end.year + 1))
            for yr in years:
                if not args.backup_only:
                    _process_mrms_s3_year(yr, d_start, d_end, args.out_dir, args.workers)
                if drive_folder_id:
                    backup_year_to_drive(ds_dir_name, yr, args.out_dir, drive_folder_id, force=args.force_backup)

        elif ds == "mrms_iem":
            d_start = max(MRMS_IEM_START, start_override) if start_override else MRMS_IEM_START
            d_end = min(MRMS_IEM_END, end_date)
            ds_dir_name = "mrms_gaugecorr_01h"
            years = list(range(d_start.year, d_end.year + 1))
            for yr in years:
                if not args.backup_only:
                    _process_mrms_iem_year(yr, d_start, d_end, args.out_dir, args.iem_workers, args.iem_rps)
                if drive_folder_id:
                    backup_year_to_drive(ds_dir_name, yr, args.out_dir, drive_folder_id, force=args.force_backup)

    print("ALL DONE.", flush=True)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
