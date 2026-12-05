"""Prepare a photographed HDR sky and diffuse irradiance for the landscape."""

import argparse
from pathlib import Path
import struct

import cv2
import numpy as np


def directions(height: int, width: int) -> np.ndarray:
    phi = (np.arange(width) + .5) * (2 * np.pi / width) - np.pi
    theta = (np.arange(height) + .5) * (np.pi / height)
    sin_theta = np.sin(theta)[:, None]
    return np.stack(np.broadcast_arrays(sin_theta * np.cos(phi), np.cos(theta)[:, None],
                                        sin_theta * np.sin(phi)), axis=-1)


def write_texture(path: Path, image: np.ndarray, azimuth: float, elevation: float) -> None:
    height, width = image.shape[:2]
    path.write_bytes(struct.pack("<IIff", width, height, azimuth, elevation) +
                     image.astype("<f2").tobytes())


def bake(source: Path, output: Path, preset: str) -> None:
    image = cv2.imread(str(source), cv2.IMREAD_UNCHANGED)
    if image is None or image.ndim != 3 or image.shape[1] != image.shape[0] * 2:
        raise ValueError("Expected a 2:1 Radiance HDR panorama")
    image = image[..., ::-1]
    y, x = np.unravel_index(np.argmax(image.sum(axis=-1)), image.shape[:2])
    h, w = image.shape[:2]
    azimuth = ((x + .5) / w - .5) * 2 * np.pi
    elevation = (.5 - (y + .5) / h) * np.pi
    light = np.array([np.cos(elevation) * np.cos(azimuth), np.sin(elevation),
                      np.cos(elevation) * np.sin(azimuth)])
    if preset == "dusk":
        # Retain the photographed pink horizon with a cooler upper sky. Apply
        # the grade before integration so surfaces and reflections see it too.
        altitude = np.abs(np.cos((np.arange(h) + .5) * np.pi / h))
        height = np.clip((altitude - .055) / .39, 0.0, 1.0)
        height = (height * height * (3.0 - 2.0 * height))[:, None, None]
        image = image * (np.array([1.06, .96, .98]) * (1.0 - height)
                         + np.array([.69, .88, 1.13]) * height)
    exposure = {"day": .80, "sunset": .27, "night": .030, "storm": .54, "dusk": .096}[preset]
    output.mkdir(exist_ok=True, parents=True)
    write_texture(output / f"{preset}-sky.hdrtex", np.clip(image * exposure, 0, 18), azimuth, elevation)

    # Remove the direct disc before cosine integration. The terrain evaluates it
    # separately as a shadowed directional light.
    capture_dirs = directions(64, 128).reshape(-1, 3)
    sky = cv2.resize(np.minimum(image, 5.0), (128, 64), interpolation=cv2.INTER_AREA).reshape(-1, 3)
    if preset not in ("storm", "dusk"):
        sky[capture_dirs @ light > np.cos(np.deg2rad(3.0))] = np.median(sky, axis=0)
    sin_theta = np.sqrt(np.maximum(0, 1 - capture_dirs[:, 1] ** 2))
    solid_angle = sin_theta * (2 * np.pi / 128) * (np.pi / 64)
    sample_normals = directions(32, 64).reshape(-1, 3)
    weight = np.maximum(0, sample_normals @ capture_dirs.T) * solid_angle
    irradiance = (weight @ sky * (exposure / np.pi)).reshape(32, 64, 3)
    write_texture(output / f"{preset}-diffuse.hdrtex", irradiance, azimuth, elevation)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--preset", choices=("day", "sunset", "night", "storm", "dusk"), required=True)
    args = parser.parse_args()
    bake(args.source, args.output, args.preset)
