#!/bin/sh
# Collector (2.5.42 *_lora envs) <-> AcePlug LoRa socket compatibility: source greps + host test. Run from test/host.
set -e
S=../../aceplug-lora-firmware/src/main.cpp
for p in 'LORA_FREQUENCY         = 433E6' 'LORA_SYNC_WORD         = 0xF1' 'enableCrc()' ',SOCKET CURRENT:' ',SOCKET RELAY:' ',FW:' '",ACK:"' '",LIM:"' ',ALERT:LOCKOUT,TRIP CURRENT:' ',ALERT:OVERCURRENT' ',WARN:CURRENT_HIGH' '"SET_LIMIT,"' '"RESET_LOCKOUT,"' '"RELAY_ON,"' '"RELAY_OFF,"' 'length() > 47' "deviceId.replace(\":\", \"\")"; do
  grep -qF -- "$p" "$S" || { echo "socket source lacks: $p"; exit 1; }
done
echo "socket source markers present"
${CXX:-c++} -std=c++17 -Wall -Wextra -Werror -O1 -g -I../../include -I../../lib/pc_core/src -I../../aceplug-lora-firmware/include \
  test_lora_socket_compat.cpp ../../lib/pc_core/src/lora_socket_proto.cpp -o lora_socket_compat
./lora_socket_compat
