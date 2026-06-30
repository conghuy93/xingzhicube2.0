#!/usr/bin/env python3
"""
miniZ Image Server — chay truc tiep tren Raspberry Pi (BAN TOI UU TOC DO)

Cung cap API tuong thich voi firmware miniZdog (Board_ShowImage):
  POST /slideshow/show_image   {"query": "...", "image_url": "..."}
       -> tim anh theo query (hoac tai tu image_url), chuan bi JPEG 240x240
       -> tra {"success": true, "image_url": "..."}
  GET  /frame/3/0              -> tra JPEG 240x240 vua chuan bi (channel 3 = slideshow)
  GET  /frame/<ch>/<ts>        -> generic, cung tra frame hien tai
  GET  /health                 -> kiem tra server song

TOI UU TOC DO:
  1. Cache ket qua query -> JPEG (LRU): cung tu lan 2 tra ve tuc thi (<50ms)
  2. Cache token vqd cua DuckDuckGo (~10 phut): bo qua 1 round-trip
  3. Tai song song nhieu URL ung vien, dung anh dau tien thanh cong
  4. Gioi han dung luong tai (MAX_DOWNLOAD_BYTES) + timeout ngan
  5. Tai session tai su dung (connection pooling)
  6. JPEG_QUALITY thap hon -> frame nho hon, gui nhanh hon
"""

import io
import re
import time
import logging
import threading
from collections import OrderedDict
from concurrent.futures import ThreadPoolExecutor, as_completed

import requests
from flask import Flask, request, jsonify, Response
from PIL import Image

# ----------------------------------------------------------------------------
# Cau hinh
# ----------------------------------------------------------------------------
HOST = "0.0.0.0"
PORT = 8001
DISPLAY_W = 240
DISPLAY_H = 240
JPEG_QUALITY = 72            # 72 du dep cho 240x240, frame nho hon ~30%
HTTP_TIMEOUT = 6             # giay cho moi lan tai anh (truoc la 15)
SEARCH_TIMEOUT = 5           # giay cho moi lan goi DuckDuckGo
USER_AGENT = "Mozilla/5.0 (miniZdog ImageServer)"

MAX_DOWNLOAD_BYTES = 1_500_000   # bo qua anh > 1.5MB (tai cham)
PARALLEL_DOWNLOADS = 4           # so URL tai song song
VQD_TTL = 600                    # cache token vqd 10 phut
CACHE_MAX = 512                  # so query luu cache JPEG
PREWARM_ENABLED = True           # tu dong cache tu vung pho bien luc khoi dong

# File luu API key Google theo tung MAC (ben vung qua restart)
import os
MAC_API_FILE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "mac_api.json")
GOOGLE_SAFE = "active"           # SafeSearch cho Google Custom Search

# ----------------------------------------------------------------------------
# AN TOAN NOI DUNG (content safety) — loc anh nhay cam cho tre em
# ----------------------------------------------------------------------------
# Tu khoa NSFW: neu xuat hien trong query HOAC trong URL anh -> loai bo
# Dung word boundary de tranh false positive (thong -> tổng thống, bra -> library)
NSFW_KEYWORDS_EXACT = {
    # Phai la tu doc lap — khong co tieng Viet false positive
    "bikini", "lingerie", "underwear", "panties", "panty",
    "swimsuit", "swimwear", "nude", "naked", "nsfw", "porn",
    "erotic", "boobs", "cleavage", "topless",
    "booty", "hentai", "xxx", "fetish", "bdsm",
    "onlyfans", "playboy", "stripper", "escort", "milf", "camgirl",
    # "thong" bi bo vi false positive voi "tong thong" (tieng Viet khong dau)
    # "ass" bi bo vi false positive voi "class", "bass", "glass"
    # "breast" giu lai vi du yeu to y te
    "breast",
}
# Multi-word hoac prefix an toan hon
NSFW_SUBSTRINGS = [
    "do lot", "noi y", "ban khoa than", "khoa than", "goi cam",
    "ao tam", "do boi", "nguc tran", "sexy", "sex ",
    "g-string", "thong bikini", "butt naked",
]


def _is_nsfw_text(text):
    """True neu text chua noi dung nhay cam. Dung word boundary cho tu ngan."""
    if not text:
        return False
    low = text.lower()

    # Kiem tra substring dai (an toan)
    for kw in NSFW_SUBSTRINGS:
        if kw in low:
            return True

    # Kiem tra word boundary cho tu ngan: tach thanh words (ASCII only)
    # "tong thong my" -> words = {"tong","thong","my"} -> "thong" match nhung
    # "thong" trong tieng Viet Unicode "thống" -> low="thống", khong co "thong"
    import re as _re
    # Lay tat ca "words" ASCII trong chuoi (bo Unicode)
    ascii_words = set(_re.findall(r'[a-z]+', low))
    for kw in NSFW_KEYWORDS_EXACT:
        if kw in ascii_words:
            return True

    return False


# Tu vung tieng Anh pho bien cho tre — cache san luc khoi dong de lan dau nhanh
PREWARM_WORDS = [
    # Animals
    "dog", "cat", "bird", "fish", "lion", "tiger", "elephant", "monkey",
    "rabbit", "bear", "horse", "cow", "pig", "duck", "chicken", "frog",
    "snake", "turtle", "panda", "fox", "wolf", "deer", "sheep", "goat",
    "mouse", "butterfly", "bee", "ant", "spider", "dolphin", "whale", "shark",
    # Fruits & food
    "apple", "banana", "orange", "grape", "watermelon", "strawberry",
    "mango", "lemon", "pineapple", "peach", "cherry", "egg", "bread",
    "milk", "rice", "cake", "candy", "ice cream", "pizza", "noodle",
    # Colors
    "red", "blue", "green", "yellow", "orange color", "purple", "pink",
    "black", "white", "brown",
    # Vehicles
    "car", "bus", "train", "airplane", "bicycle", "boat", "ship", "truck",
    "motorbike", "helicopter", "rocket",
    # Nature / objects
    "sun", "moon", "star", "cloud", "rain", "tree", "flower", "house",
    "school", "book", "pen", "pencil", "ball", "clock", "chair", "table",
    "door", "window", "umbrella", "balloon", "kite", "shoe", "hat",
    # Jobs
    "doctor", "teacher", "police", "farmer", "nurse", "chef", "pilot",
    # Body
    "hand", "eye", "nose", "ear", "mouth", "foot",
]

logging.basicConfig(
    level=logging.INFO,
    format="%(asctime)s [%(levelname)s] %(message)s",
)
log = logging.getLogger("miniz-img")

app = Flask(__name__)

# Frame JPEG hien tai (240x240) + khoa truy cap
_current_jpeg = None
_lock = threading.Lock()

# Session dung chung (connection pooling) — nhanh hon tao moi moi lan
_session = requests.Session()
_session.headers.update({"User-Agent": USER_AGENT})

# Cache token vqd cua DuckDuckGo: query-key -> (vqd, expire_ts)
_vqd_cache = {}
_vqd_lock = threading.Lock()

# Cache ket qua: query (lower) -> jpeg_bytes (LRU)
_jpeg_cache = OrderedDict()
_cache_lock = threading.Lock()


# ----------------------------------------------------------------------------
# Cache helpers
# ----------------------------------------------------------------------------
def cache_get(key):
    with _cache_lock:
        if key in _jpeg_cache:
            _jpeg_cache.move_to_end(key)   # danh dau vua dung
            return _jpeg_cache[key]
    return None


def cache_put(key, jpeg):
    with _cache_lock:
        _jpeg_cache[key] = jpeg
        _jpeg_cache.move_to_end(key)
        while len(_jpeg_cache) > CACHE_MAX:
            _jpeg_cache.popitem(last=False)  # bo cai cu nhat


# ----------------------------------------------------------------------------
# Luu API key Google theo tung MAC (moi thiet bi dung API rieng, khong dung chung)
# ----------------------------------------------------------------------------
import json as _json
_mac_api = {}   # mac(lower) -> {"keys": [...]}  (list serper keys, dung tuan tu)
_mac_api_lock = threading.Lock()


def _load_mac_api():
    global _mac_api
    try:
        with open(MAC_API_FILE, "r", encoding="utf-8") as f:
            data = _json.load(f)
        # Tuong thich nguoc: neu cu la {"key":...} doi sang {"keys":[...]}
        for mac, ent in data.items():
            if "key" in ent and "keys" not in ent:
                ent["keys"] = [k for k in [ent.pop("key", None)] if k]
        _mac_api = data
        log.info("Da nap API key cho %d thiet bi", len(_mac_api))
    except Exception:
        _mac_api = {}


def _save_mac_api():
    try:
        with open(MAC_API_FILE, "w", encoding="utf-8") as f:
            _json.dump(_mac_api, f)
    except Exception as e:
        log.warning("Luu mac_api loi: %s", e)


def register_mac_api(mac, keys_list, cx=None):
    """Luu danh sach Serper API key cho 1 MAC. Danh sach rong -> xoa."""
    if not mac:
        return
    mac = mac.lower().strip()
    valid = [k.strip() for k in keys_list if k and k.strip()]
    with _mac_api_lock:
        if valid:
            _mac_api[mac] = {"keys": valid}
            log.info("Da dang ky %d Serper key cho MAC %s", len(valid), mac)
        elif mac in _mac_api:
            del _mac_api[mac]
            log.info("Da xoa Serper key cua MAC %s (dung free)", mac)
        _save_mac_api()


def get_active_serper_key(mac):
    """Tra ve key dang hoat dong cho MAC (xoay vong khi het han).
    Tra ve (key, index) hoac (None, -1) neu khong co."""
    if not mac:
        return None, -1
    mac = mac.lower().strip()
    with _mac_api_lock:
        ent = _mac_api.get(mac)
    if not ent:
        return None, -1
    keys = ent.get("keys", [])
    idx = ent.get("active_idx", 0)
    if not keys:
        return None, -1
    idx = max(0, min(idx, len(keys) - 1))
    return keys[idx], idx


def rotate_serper_key(mac):
    """Chuyen sang key tiep theo khi key hien tai het quota."""
    if not mac:
        return None
    mac = mac.lower().strip()
    with _mac_api_lock:
        ent = _mac_api.get(mac)
        if not ent:
            return None
        keys = ent.get("keys", [])
        if not keys:
            return None
        idx = ent.get("active_idx", 0) + 1
        if idx >= len(keys):
            log.warning("MAC %s: tat ca %d key da het quota!", mac, len(keys))
            idx = 0  # quay lai tu dau
        ent["active_idx"] = idx
        _save_mac_api()
        log.info("MAC %s: chuyen sang key[%d/%d]", mac, idx, len(keys))
        return keys[idx]


def get_mac_api(mac):
    """Tra ve (serper_key, None) cho MAC, hoac (None, None) neu khong co."""
    key, _ = get_active_serper_key(mac)
    return key, None


def search_serper(query, api_key, max_results=8):
    """Tim anh qua Serper.dev Image Search API. Tra ve (urls, key_exhausted)."""
    urls = []
    exhausted = False
    try:
        r = _session.post(
            "https://google.serper.dev/images",
            json={"q": query, "num": min(max_results, 10), "safe": "active"},
            headers={"X-API-KEY": api_key, "Content-Type": "application/json"},
            timeout=SEARCH_TIMEOUT,
        )
        if r.status_code == 429:
            log.warning("Serper Image: key het quota (429)")
            exhausted = True
            return [], exhausted
        if r.status_code != 200:
            log.warning("Serper Image loi HTTP %d: %.200s", r.status_code, r.text)
            return [], exhausted
        data = r.json()
        for item in data.get("images", []):
            u = item.get("imageUrl") or item.get("thumbnailUrl")
            title = item.get("title", "")
            if _is_nsfw_text(u) or _is_nsfw_text(title):
                continue
            if u:
                urls.append(u)
            if len(urls) >= max_results:
                break
        log.info("Serper Image: tim duoc %d URL cho '%s'", len(urls), query)
    except Exception as e:
        log.warning("Serper Image loi: %s", e)
    return urls, exhausted


def search_serper_text(query, api_key, max_results=4):
    """Tim THONG TIN qua Serper.dev Search API. Tra ve (text, key_exhausted)."""
    exhausted = False
    try:
        r = _session.post(
            "https://google.serper.dev/search",
            json={"q": query, "num": min(max_results, 10), "hl": "vi", "safe": "active"},
            headers={"X-API-KEY": api_key, "Content-Type": "application/json"},
            timeout=SEARCH_TIMEOUT,
        )
        if r.status_code == 429:
            log.warning("Serper Search: key het quota (429)")
            exhausted = True
            return "", exhausted
        if r.status_code != 200:
            log.warning("Serper Search loi HTTP %d", r.status_code)
            return "", exhausted
        data = r.json()
        parts = []
        # Lay answerBox truoc (tra loi truc tiep)
        ab = data.get("answerBox", {})
        if ab.get("answer"):
            parts.append(ab["answer"])
        elif ab.get("snippet"):
            parts.append(ab["snippet"])
        # Them snippet tu organic results
        for item in data.get("organic", []):
            snip = item.get("snippet", "").replace("\n", " ").strip()
            if snip and not _is_nsfw_text(snip):
                parts.append(snip)
            if len(parts) >= max_results:
                break
        text = " ".join(parts)[:800]
        log.info("Serper Search: '%s' -> %d chars", query, len(text))
        return text, exhausted
    except Exception as e:
        log.warning("Serper Search loi: %s", e)
        return "", exhausted


# ----------------------------------------------------------------------------
# DuckDuckGo image search (free fallback)
# ----------------------------------------------------------------------------
def _ddg_vqd(query):
    """Lay (va cache) token vqd. Retry nhieu lan + nhieu endpoint de tranh rate-limit."""
    now = time.time()
    with _vqd_lock:
        ent = _vqd_cache.get(query)
        if ent and ent[1] > now:
            return ent[0]

    endpoints = [
        ("https://duckduckgo.com/", {"q": query}),
        ("https://duckduckgo.com/", {"q": query, "ia": "images", "iax": "images"}),
        ("https://html.duckduckgo.com/html/", {"q": query}),
    ]
    patterns = (r'vqd=["\']([\d-]+)["\']', r'vqd=([\d-]+)\&', r'vqd=([\d-]+)', r'"vqd":"([\d-]+)"')

    for attempt in range(3):
        for url, params in endpoints:
            try:
                r = _session.get(url, params=params, timeout=SEARCH_TIMEOUT)
                for pat in patterns:
                    m = re.search(pat, r.text)
                    if m:
                        vqd = m.group(1)
                        with _vqd_lock:
                            _vqd_cache[query] = (vqd, now + VQD_TTL)
                        return vqd
            except Exception as e:
                log.debug("vqd attempt loi: %s", e)
        time.sleep(0.5 * (attempt + 1))  # backoff truoc khi thu lai

    log.warning("Lay vqd that bai sau retry: %s", query)
    return None


def search_openverse(query, max_results=8):
    """Tim anh qua Openverse API (CC images, mien phi, khong token, on dinh)."""
    urls = []
    try:
        r = _session.get(
            "https://api.openverse.org/v1/images/",
            params={
                "q": query,
                "page_size": max_results,
                "mature": "false",       # loc noi dung nguoi lon
                "license_type": "all",
            },
            headers={"Accept": "application/json"},
            timeout=SEARCH_TIMEOUT,
        )
        if r.status_code != 200:
            return []
        data = r.json()
        for item in data.get("results", []):
            u = item.get("url") or item.get("thumbnail")
            title = item.get("title", "")
            if _is_nsfw_text(u) or _is_nsfw_text(title):
                continue
            if u:
                urls.append(u)
            if len(urls) >= max_results:
                break
    except Exception as e:
        log.debug("Openverse loi: %s", e)
    return urls


def search_image_urls(query, max_results=8, google_key=None, google_cx=None, mac=None):
    """Tim URL anh: uu tien Serper(neu co API, tu xoay key khi het), roi Openverse, roi DDG."""
    # 0. Serper.dev — chinh xac, nhanh, tu xoay key khi het quota
    if google_key:
        urls, exhausted = search_serper(query, google_key, max_results)
        if exhausted and mac:
            # Key hien tai het, thu key tiep theo
            next_key = rotate_serper_key(mac)
            if next_key and next_key != google_key:
                urls, _ = search_serper(query, next_key, max_results)
        if urls:
            return urls
        log.info("Serper khong co ket qua, dung free fallback")

    # 1. Openverse — nhanh, on dinh, an toan
    urls = search_openverse(query, max_results)
    if urls:
        return urls

    # 2. Fallback: DuckDuckGo (SafeSearch strict)
    try:
        vqd = _ddg_vqd(query)
        if not vqd:
            log.warning("Khong lay duoc vqd token cho query: %s", query)
            return []

        params = {
            "l": "us-en", "o": "json", "q": query,
            "vqd": vqd, "f": ",,,", "p": "1",   # p=1: SafeSearch strict
        }
        headers = {
            "Accept": "application/json, text/javascript, */*; q=0.01",
            "Referer": "https://duckduckgo.com/",
            "Cookie": "kl=us-en; p=1; kp=1",
        }
        r = _session.get(
            "https://duckduckgo.com/i.js",
            params=params, headers=headers, timeout=SEARCH_TIMEOUT,
        )
        data = r.json()
        for item in data.get("results", []):
            u = item.get("image")
            title = item.get("title", "")
            src = item.get("url", "")
            if _is_nsfw_text(u) or _is_nsfw_text(title) or _is_nsfw_text(src):
                continue
            if u:
                urls.append(u)
            if len(urls) >= max_results:
                break
    except Exception as e:
        log.warning("Tim anh DuckDuckGo loi: %s", e)
    return urls


# ----------------------------------------------------------------------------
# Tai + xu ly anh
# ----------------------------------------------------------------------------
def download_image(url):
    """Tai anh tu URL (gioi han dung luong), tra PIL.Image (RGB) hoac None."""
    try:
        resp = _session.get(url, timeout=HTTP_TIMEOUT, stream=True)
        if resp.status_code != 200:
            return None
        # Bo qua anh qua lon theo Content-Length neu co
        clen = resp.headers.get("Content-Length")
        if clen and clen.isdigit() and int(clen) > MAX_DOWNLOAD_BYTES:
            log.info("Bo qua anh lon (%s bytes): %s", clen, url)
            return None
        # Tai theo chunk, dung khi vuot nguong
        buf = io.BytesIO()
        total = 0
        for chunk in resp.iter_content(chunk_size=16384):
            if not chunk:
                break
            total += len(chunk)
            if total > MAX_DOWNLOAD_BYTES:
                log.info("Bo qua anh vuot nguong khi tai: %s", url)
                return None
            buf.write(chunk)
        buf.seek(0)
        img = Image.open(buf)
        img.load()
        return img.convert("RGB")
    except Exception:
        return None


def prepare_jpeg(img):
    """Resize + letterbox anh PIL ve 240x240, nen den, tra bytes JPEG."""
    src_w, src_h = img.size
    scale = min(DISPLAY_W / src_w, DISPLAY_H / src_h)
    new_w = max(1, int(src_w * scale))
    new_h = max(1, int(src_h * scale))
    resized = img.resize((new_w, new_h), Image.BILINEAR)  # BILINEAR nhanh hon LANCZOS

    canvas = Image.new("RGB", (DISPLAY_W, DISPLAY_H), (0, 0, 0))
    off_x = (DISPLAY_W - new_w) // 2
    off_y = (DISPLAY_H - new_h) // 2
    canvas.paste(resized, (off_x, off_y))

    buf = io.BytesIO()
    canvas.save(buf, format="JPEG", quality=JPEG_QUALITY, optimize=False)
    return buf.getvalue()


def set_current_jpeg(jpeg_bytes):
    global _current_jpeg
    with _lock:
        _current_jpeg = jpeg_bytes


def get_current_jpeg():
    with _lock:
        return _current_jpeg


def resolve_and_prepare(query, image_url, google_key=None, google_cx=None, mac=None):
    """
    Tra ve (ok, used_url).
    0. Loc an toan: query nhay cam -> tu choi.
    1. Kiem tra cache truoc (theo query).
    2. Neu co image_url: thu tai trong cac ung vien.
    3. Tai SONG SONG nhieu URL, dung anh dau tien thanh cong.
    """
    # --- 0. Chan query nhay cam ngay tu dau ---
    if _is_nsfw_text(query) or _is_nsfw_text(image_url):
        log.warning("BLOCKED: query/URL nhay cam, tu choi")
        return False, ""

    # Cache key gom ca nguon (serper vs free) de anh khong lan nhau giua thiet bi
    src_tag = "s" if google_key else "f"
    cache_key = (src_tag + ":" + query.lower().strip()) if query else None

    # --- 1. Cache hit (chi khi tim theo query, khong phai image_url cu the) ---
    if cache_key and not image_url:
        cached = cache_get(cache_key)
        if cached:
            set_current_jpeg(cached)
            log.info("CACHE HIT: '%s' (%d bytes)", cache_key, len(cached))
            return True, "cache"

    # --- 2. Gom danh sach URL ung vien ---
    candidates = []
    if image_url:
        candidates.append(image_url)
    if query:
        candidates.extend(search_image_urls(query, google_key=google_key, mac=mac))

    if not candidates:
        return False, ""

    # --- 3. Tai song song, lay anh dau tien tai+resize thanh cong ---
    def _try(url):
        img = download_image(url)
        if img is None:
            return None
        try:
            return (url, prepare_jpeg(img))
        except Exception:
            return None

    # Chia lo PARALLEL_DOWNLOADS de khong mo qua nhieu ket noi
    with ThreadPoolExecutor(max_workers=PARALLEL_DOWNLOADS) as ex:
        # Uu tien thu lo dau tien song song
        batch = candidates[:PARALLEL_DOWNLOADS]
        rest = candidates[PARALLEL_DOWNLOADS:]
        futures = {ex.submit(_try, u): u for u in batch}
        while futures:
            for fut in as_completed(list(futures)):
                futures.pop(fut, None)
                res = fut.result()
                if res:
                    used_url, jpeg = res
                    set_current_jpeg(jpeg)
                    if cache_key:
                        cache_put(cache_key, jpeg)
                    log.info("Da chuan bi anh 240x240 (%d bytes) tu: %s",
                             len(jpeg), used_url)
                    return True, used_url
                # Nap them ung vien tiep theo neu con
                if rest:
                    nxt = rest.pop(0)
                    futures[ex.submit(_try, nxt)] = nxt
                break  # quay lai as_completed voi tap futures moi

    return False, ""


# ----------------------------------------------------------------------------
# Pre-warm: cache san tu vung pho bien luc khoi dong (chay nen)
# ----------------------------------------------------------------------------
def _prewarm_one(query):
    """Tim + chuan bi + cache 1 tu, KHONG doi frame dang hien thi."""
    key = query.lower().strip()
    if cache_get(key):
        return False  # da co
    urls = search_image_urls(query, max_results=PARALLEL_DOWNLOADS)
    for url in urls:
        img = download_image(url)
        if img is None:
            continue
        try:
            jpeg = prepare_jpeg(img)
        except Exception:
            continue
        cache_put(key, jpeg)
        return True
    return False


def prewarm_worker():
    """Cache dan tu vung pho bien o background, khong chan server."""
    time.sleep(3)  # cho server san sang
    log.info("PREWARM: bat dau cache %d tu vung...", len(PREWARM_WORDS))
    done = 0
    for w in PREWARM_WORDS:
        try:
            if _prewarm_one(w):
                done += 1
        except Exception as e:
            log.info("PREWARM loi '%s': %s", w, e)
        time.sleep(1.5)  # gian cach giua cac tu — tranh bi DuckDuckGo rate-limit
    log.info("PREWARM: xong, da cache %d/%d tu (cache_size=%d)",
             done, len(PREWARM_WORDS), len(_jpeg_cache))


# ----------------------------------------------------------------------------
# Routes
# ----------------------------------------------------------------------------
@app.route("/slideshow/show_image", methods=["POST"])
def show_image():
    data = request.get_json(silent=True) or {}
    query = (data.get("query") or "").strip()
    image_url = (data.get("image_url") or "").strip()
    mac = (data.get("mac") or "").strip()
    # Nhan 1-3 serper key
    req_keys = [k for k in [
        (data.get("serper_key") or data.get("google_key") or "").strip(),
        (data.get("serper_key2") or "").strip(),
        (data.get("serper_key3") or "").strip(),
    ] if k]
    t0 = time.time()
    log.info("POST /slideshow/show_image query='%s' mac='%s'", query, mac)

    # Neu request mang theo key -> dang ky cho MAC nay
    if mac and req_keys:
        register_mac_api(mac, req_keys)

    # Lay key hien tai cho MAC nay (tu dong xoay khi het quota)
    g_key, g_cx = get_mac_api(mac)

    if not query and not image_url:
        return jsonify({"success": False, "msg": "missing query/image_url"}), 400

    ok, used_url = resolve_and_prepare(query, image_url, google_key=g_key, google_cx=g_cx, mac=mac)
    dt = (time.time() - t0) * 1000
    if not ok:
        log.info("That bai sau %.0fms", dt)
        return jsonify({"success": False, "msg": "no image found"}), 200

    src = "serper" if g_key else "free"
    log.info("Xong sau %.0fms (src=%s)", dt, src)
    return jsonify({"success": True, "image_url": used_url}), 200


@app.route("/web_search", methods=["POST", "GET"])
def web_search():
    """Tim thong tin real-time qua Serper Search API (tu xoay key).
    Params: query, mac. Fallback: Wikipedia neu khong co key."""
    if request.method == "POST":
        data = request.get_json(silent=True) or {}
    else:
        data = request.args
    query = (data.get("query") or "").strip()
    mac = (data.get("mac") or "").strip()
    # Nhan 3 keys, tu dong dang ky cho MAC nay neu gui kem
    req_keys = [k for k in [
        (data.get("serper_key") or "").strip(),
        (data.get("serper_key2") or "").strip(),
        (data.get("serper_key3") or "").strip(),
    ] if k]
    if mac and req_keys:
        register_mac_api(mac, req_keys)

    if not query:
        return jsonify({"success": False, "msg": "missing query"}), 400
    if _is_nsfw_text(query):
        return jsonify({"success": False, "msg": "blocked"}), 200

    t0 = time.time()
    g_key, _ = get_mac_api(mac)
    text = ""
    src = "free"

    if g_key:
        text, exhausted = search_serper_text(query, g_key)
        src = "serper"
        if exhausted and mac:
            next_key = rotate_serper_key(mac)
            if next_key and next_key != g_key:
                text, _ = search_serper_text(query, next_key)

    if not text:
        text = _search_text_free_wiki(query)
        src = "free"

    dt = (time.time() - t0) * 1000
    log.info("WEB_SEARCH q='%s' src=%s %.0fms len=%d", query, src, dt, len(text))
    if not text:
        return jsonify({"success": False, "msg": "no info"}), 200
    return jsonify({"success": True, "text": text, "src": src}), 200


def _search_text_free_wiki(query):
    """Free fallback: Wikipedia vi -> en."""
    for lang in ("vi", "en"):
        try:
            r = _session.get(
                f"https://{lang}.wikipedia.org/w/api.php",
                params={"format":"json","action":"query","prop":"extracts",
                        "exintro":"1","explaintext":"1",
                        "generator":"search","gsrsearch":query,"gsrlimit":"1"},
                headers={"Accept":"application/json"},
                timeout=SEARCH_TIMEOUT,
            )
            data = r.json()
            for _, page in data.get("query",{}).get("pages",{}).items():
                txt = (page.get("extract") or "").replace("\n"," ").strip()
                if txt and not _is_nsfw_text(txt):
                    return txt[:800]
        except Exception as e:
            log.debug("Wiki %s loi: %s", lang, e)
    return ""


@app.route("/register_api", methods=["POST", "GET"])
def register_api():
    """Dang ky Serper keys (1-3) cho 1 MAC. Params: mac, serper_key, serper_key2, serper_key3.
    Gui mac + serper_key rong (hoac clear=1) de xoa key -> Pi quay ve free."""
    if request.method == "POST":
        data = request.get_json(silent=True) or {}
    else:
        data = request.args
    mac = (data.get("mac") or "").strip()
    if not mac:
        return jsonify({"success": False, "msg": "missing mac"}), 400

    # clear=1 hoac tat ca key deu rong -> xoa
    if data.get("clear") == "1" or data.get("clear") is True:
        register_mac_api(mac, [])
        log.info("Xoa Serper key cho MAC %s (user request)", mac)
        return jsonify({"success": True, "mac": mac.lower(), "has_api": False, "key_count": 0}), 200

    keys = [k for k in [
        (data.get("serper_key") or data.get("google_key") or "").strip(),
        (data.get("serper_key2") or "").strip(),
        (data.get("serper_key3") or "").strip(),
    ] if k]
    register_mac_api(mac, keys)
    return jsonify({"success": True, "mac": mac.lower(), "has_api": bool(keys), "key_count": len(keys)}), 200


@app.route("/frame/<int:channel>/<int:ts>", methods=["GET"])
def frame(channel, ts):
    jpeg = get_current_jpeg()
    if not jpeg:
        return Response("no frame", status=404)
    return Response(jpeg, mimetype="image/jpeg")


@app.route("/health", methods=["GET"])
def health():
    return jsonify({
        "ok": True,
        "has_frame": get_current_jpeg() is not None,
        "cache_size": len(_jpeg_cache),
    })


@app.route("/", methods=["GET"])
def index():
    return (
        "miniZ Image Server dang chay (ban toi uu).<br>"
        "POST /slideshow/show_image  GET /frame/3/0  GET /health"
    )


if __name__ == "__main__":
    log.info("miniZ Image Server lang nghe tai http://%s:%d", HOST, PORT)
    _load_mac_api()
    if PREWARM_ENABLED:
        threading.Thread(target=prewarm_worker, daemon=True).start()
    app.run(host=HOST, port=PORT, threaded=True)
