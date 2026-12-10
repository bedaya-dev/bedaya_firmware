#!/usr/bin/env bash
# Makes a private CA and a server certificate for the local TLS broker
# (tool/broker.sh, port 8883), valid for this PC's LAN IP.
#
#   tool/tls/make-certs.sh        # writes tool/tls/out/ (git-ignored)
#
# out/ca.crt      the CA the ESP32 trusts (also out/ca_cert.h for sketches)
# out/ca.key      the CA's private key: keep it secret, never on a board
# out/server.*    the broker's certificate and key
#
# EC P-256 keys: the TLS handshake on an ESP32 is much faster than RSA.
# Development only. Run it again if your LAN IP changes.
set -euo pipefail
cd "$(dirname "$0")"
mkdir -p out && cd out
IP="$(ip -4 route get 1.1.1.1 | awk '{for (i=1;i<NF;i++) if ($i=="src") print $(i+1)}')"

openssl ecparam -name prime256v1 -genkey -noout -out ca.key
openssl req -x509 -new -key ca.key -sha256 -days 3650 \
  -subj "/CN=Bedaya dev CA" -out ca.crt

openssl ecparam -name prime256v1 -genkey -noout -out server.key
openssl req -new -key server.key -subj "/CN=$IP" -out server.csr
cat > server.ext <<EXT
basicConstraints=CA:FALSE
keyUsage=digitalSignature
extendedKeyUsage=serverAuth
subjectAltName=IP:$IP,DNS:$IP,DNS:localhost
EXT
openssl x509 -req -in server.csr -CA ca.crt -CAkey ca.key -CAcreateserial \
  -days 825 -sha256 -extfile server.ext -out server.crt
rm -f server.csr server.ext ca.srl
chmod 644 server.key  # the broker runs as another user inside Docker

{
  echo "// The local dev CA from tool/tls/make-certs.sh. Not a secret."
  echo "#pragma once"
  echo "static const char BROKER_CA_CERT[] = R\"PEM("
  cat ca.crt
  echo ")PEM\";"
} > ca_cert.h

openssl verify -CAfile ca.crt server.crt
echo "Certificates for $IP in tool/tls/out/"
