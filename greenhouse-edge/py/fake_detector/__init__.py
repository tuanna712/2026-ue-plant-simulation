"""Stand-in model server for docs/detector-api.md: uv run -m fake_detector."""

from fake_detector.blobs import BlobSettings, find_lesions, lesion_mask
from fake_detector.server import ServerOptions, make_server

__all__ = ["BlobSettings", "ServerOptions", "find_lesions", "lesion_mask", "make_server"]
