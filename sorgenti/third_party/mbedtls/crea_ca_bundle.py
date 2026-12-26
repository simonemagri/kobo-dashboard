#!/usr/bin/env python3
"""Genera kd_ca_bundle.c dal bundle Mozilla di certifi.
Rifiuta ogni radice che non sia di Mozilla: quelle locali (proxy di sviluppo) in /usr/local/share/ca-certificates e ~/.ccr."""
import glob, os, sys, warnings
warnings.simplefilter('ignore')
import certifi
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
fp = lambda c: c.fingerprint(hashes.SHA256())
load = lambda p: x509.load_pem_x509_certificates(open(p, 'rb').read())
local = {fp(c) for p in glob.glob('/usr/local/share/ca-certificates/*.crt') + glob.glob(os.path.expanduser('~/.ccr/*ca*.crt'))
         if 'bundle' not in p for c in load(p)}
certs = [c for c in load(certifi.where()) if fp(c) not in local]
bad = [c.subject.rfc4514_string() for c in certs if any(w in c.subject.rfc4514_string().lower() for w in ('anthropic', 'proxy', 'egress', 'intercept'))]
if bad: sys.exit('radici sospette: %s' % bad)
out = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'kd_ca_bundle.c')
ders = [c.public_bytes(serialization.Encoding.DER) for c in certs]
with open(out, 'w') as f:
    f.write('/* Generato da crea_ca_bundle.py: %d radici Mozilla, certifi %s. Formato: 2 byte di lunghezza (big endian) + DER, fine con 0,0. */\n' % (len(ders), certifi.__version__))
    f.write('#include <stddef.h>\nconst unsigned char kd_ca_bundle[] = {\n')
    for c, d in zip(certs, ders):
        f.write('/* %s */\n' % c.subject.rfc4514_string().replace('*/', '').replace('/*', ''))
        b = len(d).to_bytes(2, 'big') + d
        for i in range(0, len(b), 32): f.write(','.join(map(str, b[i:i + 32])) + ',\n')
    f.write('0,0};\n')
print(len(ders), 'radici,', sum(map(len, ders)), 'byte')
