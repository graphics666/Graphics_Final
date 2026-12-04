"""Bake aligned USGS 3DEP elevation and USDA NAIP surface classes for the Tetons."""

import argparse
from pathlib import Path
from urllib.parse import urlencode
from urllib.request import Request, urlopen

import cv2
import numpy as np
from PIL import Image
import tifffile


LON, LAT = -110.714, 43.752
HALF_SPAN = 256
METERS_PER_UNIT = 30
LON_RADIUS = HALF_SPAN * METERS_PER_UNIT / 80250
LAT_RADIUS = HALF_SPAN * METERS_PER_UNIT / 111111
BOUNDS = LON - LON_RADIUS, LAT - LAT_RADIUS, LON + LON_RADIUS, LAT + LAT_RADIUS
ELEVATION = "https://elevation.nationalmap.gov/arcgis/rest/services/3DEPElevation/ImageServer"
IMAGERY = "https://imagery.nationalmap.gov/arcgis/rest/services/USGSNAIPImagery/ImageServer"


def download(cache: Path) -> None:
    cache.mkdir(parents=True, exist_ok=True)
    common = {"bbox": ",".join(map(str, BOUNDS)), "bboxSR": 4326, "imageSR": 4326,
              "adjustAspectRatio": "false", "interpolation": "RSP_BilinearInterpolation", "f": "image"}
    sources = (
        ("teton-dem.tif", ELEVATION, {"size": "1536,1536", "format": "tiff", "compression": "None", "pixelType": "F32"}, (b"II", b"MM")),
        ("teton-naip.png", IMAGERY, {"size": "2048,2048", "format": "png", "bandIds": "0,1,2"}, (b"\x89PNG",)),
        ("teton-ir.png", IMAGERY, {"size": "2048,2048", "format": "png", "bandIds": "3,0,1"}, (b"\x89PNG",)),
    )
    for name, service, params, signature in sources:
        path = cache / name
        if path.exists():
            continue
        request = Request(service + "/exportImage?" + urlencode({**common, **params}),
                          headers={"User-Agent": "Campfire Meadow public terrain asset bake"})
        with urlopen(request, timeout=60) as reply:
            data = reply.read()
        if not data.startswith(signature):
            raise ValueError(f"Invalid National Map download for {name}: {data[:100]!r}")
        path.write_bytes(data)


def ramp(lo: float, hi: float, value: np.ndarray) -> np.ndarray:
    t = np.clip((value - lo) / (hi - lo), 0, 1)
    return t * t * (3 - 2 * t)


def blend(a, b, amount: np.ndarray) -> np.ndarray:
    return a * (1 - amount[..., None]) + b * amount[..., None]


def bake(cache: Path, output: Path) -> None:
    with tifffile.TiffFile(cache / "teton-dem.tif") as source:
        page = source.pages[0]
        _, _, _, west, north, _ = page.tags["ModelTiepointTag"].value
        step_lon, step_lat, _ = page.tags["ModelPixelScaleTag"].value
        dem = page.asarray()
    h, w = dem.shape
    if not np.allclose((west, north - step_lat * h, west + step_lon * w, north), BOUNDS, rtol=0, atol=1e-5):
        raise ValueError("Elevation crop does not match the terrain coordinates")
    if not np.isfinite(dem).all() or dem.min() < 1500 or dem.max() > 4600:
        raise ValueError("Unexpected elevations in the Teton crop")

    rgb = np.asarray(Image.open(cache / "teton-naip.png").convert("RGB"), dtype=np.float32) / 255
    cir = np.asarray(Image.open(cache / "teton-ir.png").convert("RGB"), dtype=np.float32) / 255
    if rgb.shape != (2048, 2048, 3) or cir.shape != rgb.shape or np.mean(abs(rgb[..., :2] - cir[..., 1:])) > .005:
        raise ValueError("Natural color and near-infrared bands are misaligned")
    height = cv2.resize(dem, (rgb.shape[1], rgb.shape[0]), interpolation=cv2.INTER_LINEAR)
    y = rgb @ np.array([.2126, .7152, .0722], dtype=np.float32)
    nir = cir[..., 0]
    ndvi = (nir - rgb[..., 0]) / np.maximum(nir + rgb[..., 0], .01)
    water = (1 - ramp(.06, .16, nir)) * (1 - ramp(2230, 2460, height))
    foliage = ramp(.025, .29, ndvi) * (1 - water)
    forest = ramp(.10, .33, ndvi) * (1 - ramp(.40, .58, y)) * (1 - ramp(2970, 3340, height))
    forest *= 1 - water
    snow = ramp(3250, 3550, height) * ramp(.67, .83, y) * ramp(.81, .97, rgb[..., 2] / np.maximum(rgb[..., 0], .02))

    # Keep the aerial material breaks, but replace the photographed illumination
    # with bounded reflectance. A cast shadow in the flight must not stay black at noon.
    regional = cv2.GaussianBlur(y, (0, 0), 10)
    relief = np.clip((y - regional) * .22, -.046, .053)
    rock = np.array([.526, .512, .486]) + ((np.clip(regional, .27, .75) - .49) * .33 + relief)[..., None]
    rock += (rgb - y[..., None]) * .32
    meadow = blend(np.array([.477, .463, .328]), np.array([.339, .401, .262]), foliage)
    meadow += ((np.clip(y, .26, .71) - .48) * .13)[..., None]
    mountains = blend(rock, meadow, foliage)
    mountains = blend(mountains, meadow * .51 + np.array([.085, .100, .080]), forest)
    mountains = blend(mountains, np.array([.434, .444, .360]), water)
    mountains = blend(mountains, np.array([.815, .823, .821]), snow * .90)

    output.mkdir(parents=True, exist_ok=True)
    rgba = np.dstack((np.clip(mountains, 0, 1), np.clip(forest, 0, 1)))
    # World +X is north, and +Z is west. TGA scanlines start at world -Z.
    surface = np.uint8(np.rint(rgba[::-1, ::-1].swapaxes(0, 1) * 255))
    Image.fromarray(surface, "RGBA").save(output / "teton-surface.tga", orientation=1)

    # Height mesh samples include the outer edges of the crop, while geospatial
    # raster values are located at pixel centers.
    cols = np.linspace(-.5, w - .5, w, dtype=np.float32)
    rows = np.linspace(-.5, h - .5, h, dtype=np.float32)
    x, z = np.meshgrid(cols, rows)
    edge_aligned = cv2.remap(dem, x, z, cv2.INTER_LINEAR, borderMode=cv2.BORDER_REPLICATE)
    scene_height = np.clip((edge_aligned[::-1, ::-1].T - 2074) * .033 / 96, 0, 1)
    (output / "teton.pgm").write_bytes(f"P5\n{h} {w}\n65535\n".encode() +
                                      np.rint(scene_height * 65535).astype(">u2").tobytes())


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("cache", type=Path)
    cli.add_argument("output", type=Path)
    cli.add_argument("--download", action="store_true")
    args = cli.parse_args()
    if args.download:
        download(args.cache)
    bake(args.cache, args.output)
