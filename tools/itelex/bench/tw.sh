#!/bin/sh
# two test twins. Needs the engine esp32sim in $TWINS and a flash.bin in $TWINS/a and $TWINS/b (a copy of a twin's)
# two test twins: tw.sh start a|b seconds; tw.sh stop a|b. Web: a 8181, b 8281. The line: a 9134, b 9234
R=/Applications/TWIN-NickoScopeMatrix-64x128.app/Contents/Resources; T=${TWINS:-$HOME/twin/telex}
case $2 in a) N=1; M=02:54:57:49:BB:01;; b) N=2; M=02:54:57:49:BB:02;; c) N=3; M=02:54:57:49:BB:03;; *) exit 1;; esac
case $1 in
start) cd $T/$2 && exec $T/esp32sim --board panel --boot rom --rom $R/rom/esp32s3_rev0_rom.elf --flash-image $R/firmware/merged.bin --flash-mb 32 --flash-id c28039 --psram-mb 16 --efuse-regs $R/efuse-opi.txt --console usb --no-dump --flash-persist $T/$2/flash.bin --mac $M --cpi 2.45 --web 879$((N+4)) --web-dir $R/web --serial-tcp 401$N --wifi ssid=TWIN-AP,psk=a2zq8wpnu34q --hostfwd tcp:8${N}81-80 --hostfwd tcp:9${N}34-134 --hostfwd udp:422$N-4210 --hostfwd udp:423$N-4211 --max-seconds ${3:-3000} > $T/$2/engine.log 2>&1 ;;
stop) pkill -TERM -f "$T/$2/flash.bin" ;;
esac
