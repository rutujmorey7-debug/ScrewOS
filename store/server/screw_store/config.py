import os
from dataclasses import dataclass, field
from pathlib import Path


@dataclass
class Settings:
    data_dir: Path = field(default_factory=lambda: Path(os.environ.get("SCREW_STORE_DATA", "./store-data")))
    max_package_bytes: int = int(os.environ.get("SCREW_STORE_MAX_PACKAGE", 64 * 1024 * 1024))
    max_image_bytes: int = 4 * 1024 * 1024
    session_days: int = 14
    rate_limit_per_minute: int = int(os.environ.get("SCREW_STORE_RATE", 240))
    login_limit_per_minute: int = 10
    clamscan: str = os.environ.get("SCREW_STORE_CLAMSCAN", "")  # path to clamscan/clamdscan; empty = not configured
    require_scan: bool = False  # when true, uploads fail unless the scanner ran and found nothing

    @property
    def db_path(self) -> Path:
        return self.data_dir / "store.db"

    @property
    def media_dir(self) -> Path:
        return self.data_dir / "media"

    @property
    def packages_dir(self) -> Path:
        return self.data_dir / "packages"

    @property
    def key_path(self) -> Path:
        return self.data_dir / "signing-key.pem"
