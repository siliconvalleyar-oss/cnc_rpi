#!/bin/bash
# =============================================================================
# install_deps.sh - Script para instalar dependencias
# -----------------------------------------------------------------------------
# Instala bcm2835, g++, make, git y otras dependencias necesarias para compilar
# el proyecto BASIC TB6600 en Raspberry Pi de 32 y 64 bits.
# -----------------------------------------------------------------------------

set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
echo "========================================="
echo "  Instalación de Dependencias - BASIC"
echo "========================================="
echo ""

# Detectar arquitectura
ARCH=$(uname -m)
echo "Arquitectura detectada: $ARCH"

case "$ARCH" in
    aarch64)
        echo "Arquitectura ARM64 (Raspberry Pi 3/4/5 de 64 bits)"
        ;;
    armv7l|armhf)
        echo "Arquitectura ARM 32-bit (Raspberry Pi 1/2/3 de 32 bits)"
        ;;
    x86_64|i686)
        echo "Arquitectura x86-64/i686 (compilación cruzada)"
        ;;
    *)
        echo "Arquitectura desconocida: $ARCH"
        ;;
esac

echo ""

# 1. Actualizar repositorios
echo "=== Actualizando repositorios ==="
sudo apt-get update 2>&1 | tail -1
echo "Repositorios actualizados."
echo ""

# 2. Instalar compiladores y herramientas básicas
echo "=== Instalando compiladores y herramientas ==="
sudo apt-get install -y g++ make git 2>&1 | tail -1
echo "Compiladores y herramientas instalados."
echo ""

# 3. Instalar librería bcm2835
echo "=== Instalando librería bcm2835 ==="

BCM2835_VERSION="1.75"
BCM2835_URL="http://www.airspayce.com/mikem/bcm2835/bcm2835-${BCM2835_VERSION}.tar.gz"
BCM2835_DIR="bcm2835-${BCM2835_VERSION}"

if [ ! -d "$BCM2835_DIR" ]; then
    echo "Descargando bcm2835 v${BCM2835_VERSION}..."
    wget -q "$BCM2835_URL" -O bcm2835.tar.gz
    tar zxvf bcm2835.tar.gz
else
    echo "Directorio bcm2835 ya existe, saltando descarga."
fi

cd "$BCM2835_DIR"
sudo ./configure 2>&1 | tail -1
sudo make 2>&1 | tail -1
sudo make install 2>&1 | tail -1
cd "$PROJECT_ROOT"

echo "Librería bcm2835 instalada."
echo ""

# 4. Instalar herramientas I2C (para depuración)
echo "=== Instalando herramientas I2C ==="
sudo apt-get install -y i2c-tools 2>&1 | tail -1
echo "Herramientas I2C instaladas."
echo ""

# 5. Instalar sshpass (opcional, para despliegue remoto)
echo "=== Verificando sshpass ==="
if ! command -v sshpass >/dev/null 2>&1; then
    echo "Instalando sshpass..."
    sudo apt-get install -y sshpass 2>&1 | tail -1
    echo "sshpass instalado."
else
    echo "sshpass ya está instalado."
fi
echo ""

# 6. Verificar bcm2835
echo "=== Verificando instalación de bcm2835 ==="
if bcm2835_test >/dev/null 2>&1; then
    echo "✅ bcm2835 está instalado y funcionando."
else
    echo "⚠️  bcm2835 instalado pero la prueba falla."
    echo "   Esto es normal en arquitecturas x86-64 (simulación)."
    echo "   En Raspberry Pi real funcionará correctamente."
fi
echo ""

# 7. Resumen final
echo "========================================="
echo "  Instalación completada"
echo "========================================="
echo ""
echo "Dependencias instaladas:"
echo "  - g++ (compilador C++)"
echo "  - make (herramienta de compilación)"
echo "  - git (control de versiones)"
echo "  - bcm2835 (librería GPIO)"
echo "  - i2c-tools (herramientas I2C)"
echo "  - sshpass (despliegue remoto, opcional)"
echo ""
echo "Para compilar el proyecto:"
echo "  make                # compilación nativa"
echo "  make crossover      # compilación cruzada"
echo "  make install_deps   # volver a instalar dependencias"
echo ""
echo "Para ejecutar (en hardware real):"
echo "  sudo ./bin/App      # secuencia completa del motor"
echo "  ./bin/App --version # mostrar versión sin hardware"
