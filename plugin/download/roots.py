#!/usr/bin/env python3
"""Делает roots.h из data/cacert.pem: только корневые сертификаты, нужные для GitHub."""
import base64, re, sys

NAMES = ["USERTrust ECC Certification Authority", "USERTrust RSA Certification Authority",
         "Sectigo Public Server Authentication Root E46",
         "Sectigo Public Server Authentication Root R46", "ISRG Root X1", "ISRG Root X2",
         "DigiCert Global Root G2", "DigiCert Global Root G3"]
text = open(sys.argv[1], encoding="utf-8").read().replace("\r", "")
out = ["// Сделано plugin/download/roots.py", "#pragma once"]
for i, name in enumerate(NAMES):
    found = re.search(r"^" + re.escape(name) + r"\s*\n=+\s*\n.*?-----BEGIN CERTIFICATE-----\n(.*?)-----END",
                      text, re.S | re.M)
    if not found:
        sys.exit("нет сертификата: " + name)
    der = base64.b64decode(found.group(1))
    out.append(f"static const unsigned char root{i}[] = {{{','.join(map(str, der))}}};")
out.append("static const struct { const unsigned char *data; int size; } roots[] = {")
out += [f"    {{root{i}, sizeof root{i}}}," for i in range(len(NAMES))]
out.append("};")
open(sys.argv[2], "w").write("\n".join(out) + "\n")
