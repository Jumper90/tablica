#!/usr/bin/env python3
"""Tworzy program/certs/x509_crt_bundle.bin z listy zaufanych urzędów Mozilli.

Uruchom ponownie raz na rok lub dwa: pip install -U certifi cryptography
"""
import re, struct
from pathlib import Path
import certifi
from cryptography import x509
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
pem = Path(certifi.where()).read_bytes()
c = [x509.load_pem_x509_certificate(p) for p in re.findall(rb"-----BEGIN CERTIFICATE-----.*?-----END CERTIFICATE-----", pem, re.S)]
wp = sorted({(x.subject.public_bytes(), x.public_key().public_bytes(Encoding.DER, PublicFormat.SubjectPublicKeyInfo)) for x in c})
d = struct.pack(">H", len(wp)) + b"".join(struct.pack(">HH", len(n), len(k)) + n + k for n, k in wp)
Path(__file__).parents[1].joinpath("program/certs/x509_crt_bundle.bin").write_bytes(d)
print(len(wp), "urzędów,", len(d), "B")
