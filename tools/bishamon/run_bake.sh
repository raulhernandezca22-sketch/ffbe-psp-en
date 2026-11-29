#!/bin/sh
# run_bake.sh lista.json SALIDA: hornea y reinicia el proceso si un efecto se cuelga (bake_batch sale con 3)
while true; do
  python3 -W ignore /tmp/bmbtool/bake_batch.py "$1" "$2"
  [ $? -eq 3 ] || break
done
