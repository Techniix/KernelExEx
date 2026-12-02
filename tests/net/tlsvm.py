#!/usr/bin/env python3
"""tlsvm.py: kextls/winhttp HTTPS on Windows 98 in QEMU, against openssl s_server on the
host (TLS 1.3 and TLS 1.2, a local CA trusted through kextls's certs\\local, the name
kextest.lan in the guest's HOSTS file pointing at the host, 10.0.2.2). Also checks that
a server whose certificate is not trusted, or names another host, is refused.
Uses the kexguest VM (tests/vm/guestvm.py). GPLv2."""
import subprocess
import sys
import tempfile
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "vm"))
import apptest  # noqa: E402  (FRESH: current API libraries)
from guestvm import GuestVM  # noqa: E402

W9X = Path("/home/claude/build/win9x")
tmp = Path(tempfile.mkdtemp(prefix="tlsvm-"))
ok = []


def check(name, cond, detail=""):
    ok.append(cond)
    print(("PASS " if cond else "FAIL ") + name + ("" if cond else "\n" + detail[-1500:]), flush=True)


def sh(*a):
    subprocess.run(a, check=True, capture_output=True, cwd=tmp)


# certificates valid from two days ago: the test image's clock is set from local time and
# its time zone is UTC+9, so to it the present is hours earlier than to the host
import datetime
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import NameOID

now = datetime.datetime.now(datetime.timezone.utc)


def cert(cn, issuer_cert=None, issuer_key=None, ca=False):
    key = ec.generate_private_key(ec.SECP256R1())
    name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
    b = (x509.CertificateBuilder().subject_name(name)
         .issuer_name(issuer_cert.subject if issuer_cert else name).public_key(key.public_key())
         .serial_number(x509.random_serial_number()).not_valid_before(now - datetime.timedelta(days=2))
         .not_valid_after(now + datetime.timedelta(days=30)))
    if ca:
        b = b.add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
        b = b.add_extension(x509.KeyUsage(False, False, False, False, False, True, True, False, False), critical=True)
    else:
        b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(cn)]), critical=False)
    c = b.sign(issuer_key or key, hashes.SHA256())
    return c, key


def save(c, key, stem):
    (tmp / f"{stem}.pem").write_bytes(c.public_bytes(serialization.Encoding.PEM))
    (tmp / f"{stem}.key").write_bytes(key.private_bytes(serialization.Encoding.PEM,
                                                        serialization.PrivateFormat.PKCS8,
                                                        serialization.NoEncryption()))


ca_c, ca_k = cert("KernelExEx test CA", ca=True)
save(ca_c, ca_k, "ca")
save(*cert("kextest.lan", ca_c, ca_k), "good")
save(*cert("other.example", ca_c, ca_k), "wrong")
save(*cert("kextest.lan"), "self")
servers = [subprocess.Popen(["openssl", "s_server", "-quiet", "-www", "-accept", f"0.0.0.0:{port}", "-cert", f"{c}.pem",
                             "-key", f"{c}.key", *extra], cwd=tmp, stdout=subprocess.DEVNULL,
                            stderr=subprocess.DEVNULL)
           for port, c, extra in ((4431, "good", ["-tls1_3"]), (4432, "good", ["-tls1_2"]),
                                  (4433, "wrong", []), (4434, "self", []))]
(tmp / "hosts").write_bytes(b"127.0.0.1 localhost\r\n10.0.2.2 kextest.lan\r\n")
files = dict(apptest.FRESH)
for f in ("kextls.dll", "bcrypt.dll", "winhttp.dll"):
    files[str(W9X / f)] = "C:\\WINDOWS\\KernelEx\\" + f
files[str(W9X / "kexnet_test.exe")] = "C:\\KNTEST.EXE"
files[str(tmp / "hosts")] = "C:\\WINDOWS\\HOSTS"
http = subprocess.Popen([sys.executable, "-m", "http.server", "8765", "--bind", "0.0.0.0"], cwd=tmp,
                        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
servers.append(http)
try:
    with GuestVM("/tmp/tlsvm", base=apptest.BASE, files=files,
                 drivers=["/home/claude/build/kexnet/kexem.sys", "/home/claude/build/kexbsd/kexbsd.sys",
                          str(Path(__file__).resolve().parents[2] / "drivers/kexnet/kexem.inf")],
                 extra=["-device", "e1000,netdev=n2", "-netdev", "user,id=n2"]) as g:
        a = g.agent
        a.put(str(tmp / "ca.pem"), "C:\\WINDOWS\\KernelEx\\certs\\local\\kextest.pem")
        # the base image's PCnet passes no traffic in QEMU; the e1000 with our kexem driver
        # (installed as setup does, wizards answered) gets a DHCP address
        for i in range(24):
            _, out = a.run("C:\\WINDOWS\\IPCONFIG.EXE", capture=True, timeout_ms=30000)
            if b"10.0.2.1" in out:
                break
            time.sleep(5)
        check("the guest has an address (e1000, kexem)", b"10.0.2.1" in out, out.decode("latin-1"))
        _, out = a.run("C:\\WINDOWS\\PING.EXE -n 2 10.0.2.2", capture=True, timeout_ms=60000)
        check("ping the host", b"TTL=" in out, out.decode("latin-1"))
        code, out = a.run("C:\\KNTEST.EXE get http://10.0.2.2:8765/", capture=True, timeout_ms=60000)
        check("plain HTTP to the host by address", b"200" in out, out.decode("latin-1"))
        code, out = a.run("C:\\KNTEST.EXE get http://kextest.lan:8765/", capture=True, timeout_ms=60000)
        check("plain HTTP by the HOSTS name", b"200" in out, out.decode("latin-1"))

        def get(port):
            code, out = a.run(f"C:\\KNTEST.EXE get https://kextest.lan:{port}/", capture=True, timeout_ms=120000)
            return out.decode("latin-1")
        t = get(4431)
        check("TLS 1.3 to a trusted server", "200" in t, t)
        t = get(4432)
        check("TLS 1.2 to a trusted server", "200" in t, t)
        t = get(4433)
        check("refused: the certificate names another host", "200" not in t and "cannot connect" not in t, t)
        print("   kexnet_test said: " + t.strip().splitlines()[-1] if t.strip() else "")
        t = get(4434)
        check("refused: a self-signed certificate", "200" not in t and "cannot connect" not in t, t)
        print("   kexnet_test said: " + t.strip().splitlines()[-1] if t.strip() else "")
finally:
    for s in servers:
        s.kill()
print("PASS" if all(ok) else "FAIL")
sys.exit(0 if all(ok) else 1)
