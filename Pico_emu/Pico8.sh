#!/bin/sh
# ==============================================================================
# SCRIPT: run_terracraft.sh
# DESCRIPCIÓN: Lanza TerraCraft desde RAM y retorna limpio al menú principal
# ==============================================================================

BIN_SD="/mnt/sdcard/roms/ports/Pico8/pico8_emu"
BIN_RAM="/tmp/pico8_emu"

# 1. Mantener la pantalla encendida mientras juegas
if [ -e "/sys/class/graphics/fb0/blank" ]; then
    echo 0 > /sys/class/graphics/fb0/blank 2>/dev/null
fi

# 2. Asegurar que cubevol esté activo para leer los controles (/tmp/joy_key)
if ! pidof cubevol >/dev/null 2>&1; then
    if [ -x /usr/bin/cubevol ]; then
        /usr/bin/cubevol &
        sleep 0.5
    fi
fi

# 3. Copiar el ejecutable a RAM (/tmp) para darle permisos sin bloqueo "noexec"
if [ -f "$BIN_SD" ]; then
    cp -f "$BIN_SD" "$BIN_RAM"
    chmod +x "$BIN_RAM"

    # Iniciar el juego
    "$BIN_RAM"

    # Limpiar el binario de la RAM al salir
    rm -f "$BIN_RAM"
fi

# 4. Asegurar guardado en la SD, liberar candado y regresar a zhijack.sh
sync
rm -rf /tmp/zhijack.lock 2>/dev/null
exit 0
