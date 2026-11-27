"""Image payload types shared with the C++ client (no scientific imports)."""

from dataclasses import dataclass


@dataclass(frozen=True)
class RawRgbMap:
    pixels: bytes
    width: int
    height: int
    x_step_um: float
    map_name: str
