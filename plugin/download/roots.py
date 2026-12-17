#!/usr/bin/env python3
"""Делает roots.h из data/cacert.pem: все корневые сертификаты подряд в двоичном виде."""
import base64
import re
import sys

text = open(sys.argv[1], encoding="utf-8").read().replace("\r", "")
found = [base64.b64decode(body) for body in
         re.findall(r"-----BEGIN CERTIFICATE-----\n(.*?)-----END", text, re.S)]
if len(found) < 50:
    sys.exit("мало сертификатов: %d" % len(found))
out = ["// Сделано plugin/download/roots.py", "#pragma once",
       "static const unsigned short rootSizes[] = {" + ",".join(str(len(d)) for d in found) + "};",
       "static const unsigned char rootData[] = {"]
data = b"".join(found)
out += [",".join(map(str, data[i:i + 32])) + "," for i in range(0, len(data), 32)]
out.append("};")
open(sys.argv[2], "w").write("\n".join(out) + "\n")
