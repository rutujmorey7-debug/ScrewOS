"""Ed25519 signing of published packages. The store signs  b"SCREWSTORE1\n<app_id>\n<version>\n<sha256>\n"  so a signature
binds the package hash to its identity and version (a validly signed older package cannot be replayed as another app)."""
import base64
from pathlib import Path

from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey


def signing_message(app_id: str, version: str, sha256: str) -> bytes:
    return f"SCREWSTORE1\n{app_id}\n{version}\n{sha256}\n".encode()


class Signer:
    def __init__(self, key_path: Path):
        if key_path.exists():
            self.key = serialization.load_pem_private_key(key_path.read_bytes(), password=None)
        else:
            key_path.parent.mkdir(parents=True, exist_ok=True)
            self.key = Ed25519PrivateKey.generate()
            key_path.write_bytes(self.key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
            key_path.chmod(0o600)

    def sign(self, app_id: str, version: str, sha256: str) -> str:
        return base64.b64encode(self.key.sign(signing_message(app_id, version, sha256))).decode()

    def public_pem(self) -> str:
        return self.key.public_key().public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo).decode()


def verify(public_pem: str, app_id: str, version: str, sha256: str, signature_b64: str) -> bool:
    try:
        pub = serialization.load_pem_public_key(public_pem.encode())
        assert isinstance(pub, Ed25519PublicKey)
        pub.verify(base64.b64decode(signature_b64), signing_message(app_id, version, sha256))
        return True
    except Exception:
        return False
